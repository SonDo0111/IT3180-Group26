BEGIN;

DROP TABLE IF EXISTS registration_codes;

ALTER TABLE accounts
    DROP COLUMN IF EXISTS full_name,
    DROP COLUMN IF EXISTS phone;

COMMIT;
