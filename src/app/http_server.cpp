#include "core/db/pg_database.hpp"
#include "modules/auth/api/auth_controller.hpp"
#include "modules/auth/api/auth_routes.hpp"
#include "modules/auth/infra/bcrypt_password_hasher.hpp"
#include "modules/auth/infra/openssl_token_crypto_provider.hpp"
#include "modules/auth/infra/pg_auth_repository.hpp"
#include "modules/auth/service/auth_service.hpp"
#include <charconv>
#include <crow.h>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace {

struct ServerConfig {
    std::string db_connection_string{};
    std::uint16_t port{8080};
    bool cookie_secure{true};
    std::filesystem::path static_dir{"web"};
};

// Wrapper for std::getenv()
// If someday our env is a mess remember to check this first
std::optional<std::string_view> getEnv(const char* name)
{
    const auto raw{std::getenv(name)};
    if (raw == nullptr || raw[0] == '\0') {
        return std::nullopt;
    }
    return std::string_view{raw};
}

ServerConfig loadServerConfig()
{
    ServerConfig config{};

    if (auto database_connection_string = getEnv("DB_CONNECTION_STRING")) {
        config.db_connection_string = *database_connection_string;
    }
    else if (auto database_url = getEnv("DATABASE_URL")) {
        config.db_connection_string = *database_url;
    }
    else {
        throw std::runtime_error("Missing DB_CONNECTION_STRING (or DATABASE_URL)");
    }

    if (auto port = getEnv("SERVER_PORT")) {
        std::uint16_t parsed{0};
        const std::from_chars_result res{
            std::from_chars(port->data(), port->data() + port->size(), parsed)};
        if (res.ec != std::errc{} || res.ptr != port->data() + port->size() || parsed == 0) {
            throw std::runtime_error("Invalid SERVER_PORT (expected 1..65535)");
        }
        config.port = parsed;
    }

    if (auto secure = getEnv("COOKIE_SECURE")) {
        const auto raw{*secure};
        if (raw == "true") {
            config.cookie_secure = true;
        }
        else if (raw == "false") {
            config.cookie_secure = false;
        }
        else {
            throw std::runtime_error("Invalid COOKIE_SECURE (expected true or false)");
        }
    }

    if (auto static_dir = getEnv("STATIC_DIR")) {
        config.static_dir = *static_dir;
    }

    return config;
}

crow::response serveStaticFile(const std::filesystem::path& file_path,
                               const std::string& content_type)
{
    auto error404 = []() {
        crow::response res{404, "Not Found"};

        res.set_header("Content-Type", "text/plain; charset=utf-8");
        return res;
    };
    std::error_code ec{};
    if (!std::filesystem::is_regular_file(file_path, ec)) {
        return error404();
    }
    std::ifstream input(file_path, std::ios::binary);
    if (!input) {
        return error404();
    }
    std::ostringstream buffer{};
    buffer << input.rdbuf();

    crow::response res{200, buffer.str()};
    res.set_header("Content-Type", content_type);
    return res;
}

void registerAppRoutes(crow::SimpleApp& app, const it3180::PgDatabase& db,
                       const std::filesystem::path& static_dir)
{
    CROW_ROUTE(app, "/").methods(crow::HTTPMethod::GET)([static_dir]() {
        return serveStaticFile(static_dir / "index.html", "text/html; charset=utf-8");
    });

    CROW_ROUTE(app, "/styles.css").methods(crow::HTTPMethod::GET)([static_dir]() {
        return serveStaticFile(static_dir / "styles.css", "text/css; charset=utf-8");
    });

    CROW_ROUTE(app, "/app.js").methods(crow::HTTPMethod::GET)([static_dir]() {
        return serveStaticFile(static_dir / "app.js", "application/javascript; charset=utf-8");
    });

    CROW_ROUTE(app, "/health").methods(crow::HTTPMethod::GET)([&db]() {
        const bool ok{db.ping()};

        crow::json::wvalue body;
        body["success"] = ok;
        body["message"] = ok ? "OK" : "Database unavailable.";
        crow::response res{ok ? 200 : 503, body.dump()};
        res.set_header("Content-Type", "application/json; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
        return res;
    });
}

} // namespace

int main()
{
    try {
        const ServerConfig config = loadServerConfig();

        it3180::PgDatabase db{config.db_connection_string};
        it3180::auth::PgAuthRepository auth_repo{db};
        it3180::auth::BcryptPasswordHasher password_hasher{};
        it3180::auth::OpenSslTokenCryptoProvider token_provider{};
        it3180::auth::AuthService auth_service{auth_repo, password_hasher, token_provider};
        it3180::auth::AuthController auth_controller{auth_service};

        if (!db.ping()) {
            std::cerr << "Warning: initial database ping failed; /health will report 503 until "
                         "PostgreSQL is reachable.\n";
        }

        crow::SimpleApp app;
        registerAppRoutes(app, db, config.static_dir);
        it3180::auth::registerAuthRoutes(
            app, auth_controller,
            it3180::auth::AuthRouteOption{.cookie_secure = config.cookie_secure});

        std::cout << "Starting apartment_server on port " << config.port
                  << " (cookie_secure=" << (config.cookie_secure ? "true" : "false")
                  << ", static_dir=" << config.static_dir << ")\n";

        app.port(config.port).concurrency(4).run();
        return 0;
    }
    catch (const std::exception& ex) {
        std::cerr << "Fatal startup error: " << ex.what() << '\n';
        return 1;
    }
}