BEGIN;

ALTER TABLE accounts ADD COLUMN full_name VARCHAR(120);
ALTER TABLE accounts ADD COLUMN phone VARCHAR(10) CHECK (phone ~ '^0[0-9]{9}$');

CREATE TABLE registration_codes (
    code_hash BYTEA PRIMARY KEY CHECK (octet_length(code_hash) = 32),
    role VARCHAR(32) NOT NULL CHECK (role IN ('BQT', 'THU_QUY')),
    issued_by BIGINT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
    issued_at TIMESTAMPTZ NOT NULL,
    used_at TIMESTAMPTZ CHECK (used_at >= issued_at)
);

COMMIT;
