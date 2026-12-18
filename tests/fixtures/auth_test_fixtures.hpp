#pragma once

#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_ports.hpp"
#include "modules/auth/domain/auth_repositories.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace it3180::auth::test_fixtures {

inline std::string toLowerAscii(std::string_view input)
{
    std::string out{};
    out.reserve(input.size());
    for (const std::uint8_t c : input) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        }
        else {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

// Fast deterministic password hasher: stores "hash:<plain>" and counts hash()/verify() calls
// so tests can assert timing-attack mitigation and pre-bcrypt fast-fails.
class FakePasswordHasher final : public IPasswordHasher {
public:
    std::string hash(std::string_view plain_password) const override
    {
        ++hash_calls;
        if (on_hash) {
            on_hash();
        }
        return "hash:" + std::string(plain_password);
    }

    bool verify(std::string_view plain_password, std::string_view password_hash) const override
    {
        ++verify_calls;
        if (on_verify) {
            on_verify();
        }
        return password_hash == ("hash:" + std::string(plain_password));
    }

    mutable int hash_calls{0};
    mutable int verify_calls{0};
    std::function<void()> on_hash{};
    std::function<void()> on_verify{};
};

// Deterministic token crypto provider for unit tests.
// Supports queued byte patterns for exact Crockford Base32 & collision-retry assertions.
class FakeTokenCryptoProvider final : public ITokenCryptoProvider {
public:
    void fillRandomBytes(std::span<std::uint8_t> out) const override
    {
        ++random_calls;
        if (!queued_random_blocks.empty()) {
            const std::vector<std::uint8_t> block = std::move(queued_random_blocks.front());
            queued_random_blocks.pop_front();
            assert(block.size() == out.size());
            std::copy(block.begin(), block.end(), out.begin());
            return;
        }

        const std::uint8_t seed = next_byte_seed++;
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = static_cast<std::uint8_t>((seed + i) & 0xFFU);
        }
    }

    Sha256Digest sha256(std::string_view input) const override
    {
        ++sha256_calls;
        Sha256Digest digest{};
        // Deterministic 4x64-bit FNV-1a-style mix so distinct inputs map to distinct digests.
        for (std::size_t lane = 0; lane < 4; ++lane) {
            std::uint64_t h = 0xcbf29ce484222325ULL ^
                              (static_cast<std::uint64_t>(lane + 1) * 0x9e3779b97f4a7c15ULL);
            for (const std::uint8_t b : input) {
                h ^= b;
                h *= 0x100000001b3ULL;
            }
            h ^= static_cast<std::uint64_t>(input.size());
            h *= 0x100000001b3ULL;
            for (std::size_t k = 0; k < 8; ++k) {
                digest[lane * 8 + k] = static_cast<std::uint8_t>((h >> (k * 8)) & 0xFFU);
            }
        }
        return digest;
    }

    mutable int random_calls{0};
    mutable int sha256_calls{0};
    mutable std::uint8_t next_byte_seed{1};
    mutable std::deque<std::vector<std::uint8_t>> queued_random_blocks{};
};

// In-memory repository mimicking PostgreSQL tables (accounts, sessions, login_history,
// registration_codes) with staged Unit of Work transactions, RAII rollback, and optimistic locking.
class FakeAuthRepository final : public IAuthRepository {
public:
    Account insertAccount(Account account)
    {
        if (account.id == 0) {
            account.id = next_account_id_++;
        }
        else if (account.id >= next_account_id_) {
            next_account_id_ = account.id + 1;
        }
        accounts_by_id_[account.id] = account;
        account_id_by_username_lower_[toLowerAscii(account.username)] = account.id;
        return account;
    }

    void insertRegistrationCode(const RegistrationCode& code)
    {
        registration_codes_by_hash_[code.code_hash] = code;
    }

    std::optional<Account> findAccountByUsername(std::string_view username) const override
    {
        const auto it = account_id_by_username_lower_.find(toLowerAscii(username));
        if (it == account_id_by_username_lower_.end()) {
            return std::nullopt;
        }
        return findAccountById(it->second);
    }

    std::optional<Account> findAccountById(std::int64_t account_id) const override
    {
        const auto it = accounts_by_id_.find(account_id);
        if (it == accounts_by_id_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    std::optional<Session> findSessionById(std::string_view session_id) const override
    {
        const auto it = sessions_by_id_.find(std::string(session_id));
        if (it == sessions_by_id_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    std::optional<RegistrationCode>
    findRegistrationCodeByHash(const Sha256Digest& code_hash) const override
    {
        const auto it = registration_codes_by_hash_.find(code_hash);
        if (it == registration_codes_by_hash_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    std::unique_ptr<IAuthTransactionWriter> beginWrite() override
    {
        return std::make_unique<FakeWriteTransaction>(*this);
    }

    void setAccountStatus(std::int64_t account_id, AccountStatus status)
    {
        const auto it = accounts_by_id_.find(account_id);
        assert(it != accounts_by_id_.end());
        it->second.status = status;
        it->second.version += 1;
    }

    std::size_t accountCount() const { return accounts_by_id_.size(); }
    std::size_t registrationCodeCount() const { return registration_codes_by_hash_.size(); }

    // Test inspection & fault-injection fields
    std::vector<LoginHistoryEntry> login_history{};
    bool force_next_account_update_conflict{false};
    bool force_next_create_account_conflict{false};
    bool force_next_session_update_conflict{false};
    bool force_next_revoke_zero{false};
    bool force_next_consume_code_fail{false};
    int force_next_create_code_collisions{0};
    bool throw_on_next_append_history{false};
    int active_write_tx_count{0};
    int total_write_tx_opened{0};
    int total_write_tx_committed{0};

private:
    class FakeWriteTransaction final : public IAuthTransactionWriter {
    public:
        explicit FakeWriteTransaction(FakeAuthRepository& repo)
            : repo_{repo}, staged_accounts_{repo.accounts_by_id_},
              staged_username_index_{repo.account_id_by_username_lower_},
              staged_sessions_{repo.sessions_by_id_}, staged_history_{repo.login_history},
              staged_registration_codes_{repo.registration_codes_by_hash_},
              staged_next_account_id_{repo.next_account_id_},
              staged_next_session_seq_{repo.next_session_seq_}
        {
            ++repo_.active_write_tx_count;
            ++repo_.total_write_tx_opened;
        }

        ~FakeWriteTransaction() override { --repo_.active_write_tx_count; }

        std::optional<Account> createAccount(const NewAccount& new_account) override
        {
            ensureActive();
            if (repo_.force_next_create_account_conflict) {
                repo_.force_next_create_account_conflict = false;
                return std::nullopt;
            }

            const std::string lower_user = toLowerAscii(new_account.username);
            if (staged_username_index_.contains(lower_user)) {
                return std::nullopt;
            }

            Account created{
                .id = staged_next_account_id_++,
                .username = new_account.username,
                .password_hash = new_account.password_hash,
                .role = new_account.role,
                .status = AccountStatus::Active,
                .failed_attempt_count = 0,
                .first_failed_attempt_at = std::nullopt,
                .locked_until = std::nullopt,
                .version = 1,
                .created_at = new_account.created_at,
                .updated_at = new_account.created_at,
                .full_name = new_account.full_name,
                .phone = new_account.phone,
            };
            staged_accounts_[created.id] = created;
            staged_username_index_[lower_user] = created.id;
            return created;
        }

        bool updateAccount(const Account& account) override
        {
            ensureActive();
            if (repo_.force_next_account_update_conflict) {
                repo_.force_next_account_update_conflict = false;
                return false;
            }

            const auto it = staged_accounts_.find(account.id);
            if (it == staged_accounts_.end()) {
                return false;
            }

            // Optimistic locking check: mirrors `WHERE id = $1 AND version = $2` in SQL.
            if (it->second.version != account.version) {
                return false;
            }

            Account updated = account;
            updated.version += 1;
            it->second = updated;
            return true;
        }

        Session createSession(std::int64_t account_id, TimePoint now) override
        {
            ensureActive();
            Session session{
                .id = "sess-" + std::to_string(staged_next_session_seq_++),
                .account_id = account_id,
                .status = SessionStatus::Active,
                .started_at = now,
                .last_activity_at = now,
                .ended_at = std::nullopt,
            };
            staged_sessions_[session.id] = session;
            return session;
        }

        bool updateSession(const Session& session) override
        {
            ensureActive();
            if (repo_.force_next_session_update_conflict) {
                repo_.force_next_session_update_conflict = false;
                return false;
            }

            const auto it = staged_sessions_.find(session.id);
            if (it == staged_sessions_.end() || it->second.status != SessionStatus::Active) {
                return false;
            }
            it->second = session;
            return true;
        }

        void appendLoginHistory(const LoginHistoryEntry& entry) override
        {
            ensureActive();
            if (repo_.throw_on_next_append_history) {
                repo_.throw_on_next_append_history = false;
                throw std::runtime_error("Injected DB failure during appendLoginHistory");
            }

            LoginHistoryEntry stored = entry;
            stored.id = static_cast<std::int64_t>(staged_history_.size() + 1);
            staged_history_.push_back(std::move(stored));
        }

        std::int64_t revokeAllActiveSessions(std::int64_t account_id, TimePoint now) override
        {
            ensureActive();
            if (repo_.force_next_revoke_zero) {
                repo_.force_next_revoke_zero = false;
                return 0;
            }

            std::int64_t revoked{0};
            for (auto& [id, session] : staged_sessions_) {
                if (session.account_id == account_id && session.status == SessionStatus::Active) {
                    session.status = SessionStatus::Revoked;
                    session.ended_at = now;
                    ++revoked;
                }
            }
            return revoked;
        }

        bool createRegistrationCode(const Sha256Digest& code_hash, Role role,
                                    std::int64_t issued_by, TimePoint issued_at,
                                    TimePoint expires_at) override
        {
            ensureActive();
            if (repo_.force_next_create_code_collisions > 0) {
                --repo_.force_next_create_code_collisions;
                return false;
            }

            if (staged_registration_codes_.contains(code_hash)) {
                return false;
            }

            staged_registration_codes_[code_hash] = RegistrationCode{
                .code_hash = code_hash,
                .role = role,
                .issued_by = issued_by,
                .issued_at = issued_at,
                .expires_at = expires_at,
                .used_at = std::nullopt,
                .used_by_account_id = std::nullopt,
            };
            return true;
        }

        bool consumeRegistrationCode(const Sha256Digest& code_hash, Role expected_role,
                                     std::int64_t used_by_account_id, TimePoint used_at) override
        {
            ensureActive();
            if (repo_.force_next_consume_code_fail) {
                repo_.force_next_consume_code_fail = false;
                return false;
            }

            const auto it = staged_registration_codes_.find(code_hash);
            if (it == staged_registration_codes_.end()) {
                return false;
            }
            RegistrationCode& code = it->second;
            if (code.used_at.has_value() || code.role != expected_role ||
                used_at < code.issued_at || used_at >= code.expires_at) {
                return false;
            }

            code.used_at = used_at;
            code.used_by_account_id = used_by_account_id;
            return true;
        }

        void commit() override
        {
            ensureActive();
            committed_ = true;
            repo_.accounts_by_id_ = std::move(staged_accounts_);
            repo_.account_id_by_username_lower_ = std::move(staged_username_index_);
            repo_.sessions_by_id_ = std::move(staged_sessions_);
            repo_.login_history = std::move(staged_history_);
            repo_.registration_codes_by_hash_ = std::move(staged_registration_codes_);
            repo_.next_account_id_ = staged_next_account_id_;
            repo_.next_session_seq_ = staged_next_session_seq_;
            ++repo_.total_write_tx_committed;
        }

    private:
        void ensureActive() const
        {
            if (committed_) {
                throw std::logic_error("FakeWriteTransaction already committed.");
            }
        }

        FakeAuthRepository& repo_;
        std::unordered_map<std::int64_t, Account> staged_accounts_;
        std::unordered_map<std::string, std::int64_t> staged_username_index_;
        std::unordered_map<std::string, Session> staged_sessions_;
        std::vector<LoginHistoryEntry> staged_history_;
        std::map<Sha256Digest, RegistrationCode> staged_registration_codes_;
        std::int64_t staged_next_account_id_;
        std::int64_t staged_next_session_seq_;
        bool committed_{false};
    };

    std::int64_t next_account_id_{1};
    std::int64_t next_session_seq_{1};
    std::unordered_map<std::int64_t, Account> accounts_by_id_{};
    std::unordered_map<std::string, std::int64_t> account_id_by_username_lower_{};
    std::unordered_map<std::string, Session> sessions_by_id_{};
    std::map<Sha256Digest, RegistrationCode> registration_codes_by_hash_{};
};

// Fresh isolated AuthService for every unit test function.
struct AuthTestFixture {
    FakeAuthRepository repo{};
    FakePasswordHasher hasher{};
    FakeTokenCryptoProvider crypto{};
    TimePoint now{std::chrono::hours{24 * 365 * 56}}; // Fixed deterministic timestamp
    AuthService service{repo, hasher, crypto};

    Account seedAccount(std::string username, std::string plain_password, Role role = Role::BQT,
                        AccountStatus status = AccountStatus::Active)
    {
        return repo.insertAccount(Account{
            .id = 0,
            .username = std::move(username),
            .password_hash = hasher.hash(plain_password),
            .role = role,
            .status = status,
            .failed_attempt_count = 0,
            .first_failed_attempt_at = std::nullopt,
            .locked_until = std::nullopt,
            .version = 1,
            .created_at = now,
            .updated_at = now,
        });
    }
};

} // namespace it3180::auth::test_fixtures
