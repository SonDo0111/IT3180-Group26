BEGIN;

ALTER TABLE accounts
    ADD COLUMN full_name VARCHAR(120) NULL, -- Nullable so existing rows remain valid
    ADD COLUMN phone     VARCHAR(10)  NULL,
    ADD CONSTRAINT chk_accounts_full_name_trimmed
        CHECK (full_name IS NULL OR (BTRIM(full_name) <> '' AND full_name = BTRIM(full_name))),
    ADD CONSTRAINT chk_accounts_phone_format
        CHECK (phone IS NULL OR phone ~ '^0[0-9]{9}$');

CREATE TABLE registration_codes (
    code_hash          BYTEA       PRIMARY KEY,
    role               VARCHAR(32) NOT NULL,
    issued_by          BIGINT      NOT NULL REFERENCES accounts(id) ON DELETE RESTRICT,
    issued_at          TIMESTAMPTZ NOT NULL,
    expires_at         TIMESTAMPTZ NOT NULL,
    used_at            TIMESTAMPTZ NULL,
    used_by_account_id BIGINT      NULL REFERENCES accounts(id) ON DELETE RESTRICT,

    CONSTRAINT chk_registration_codes_hash_length
        CHECK (octet_length(code_hash) = 32),
    CONSTRAINT chk_registration_codes_role
        CHECK (role IN ('BQT', 'THU_QUY')),
    CONSTRAINT chk_registration_codes_expires_after_issued
        CHECK (expires_at > issued_at),
    CONSTRAINT chk_registration_codes_used_window
        CHECK (used_at IS NULL OR (used_at >= issued_at AND used_at < expires_at)),
    CONSTRAINT chk_registration_codes_used_invariant
        CHECK (
            (used_at IS NOT NULL AND used_by_account_id IS NOT NULL)
            OR (used_at IS NULL AND used_by_account_id IS NULL)
        )
);

COMMIT;
