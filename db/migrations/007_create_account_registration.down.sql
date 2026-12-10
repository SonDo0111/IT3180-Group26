BEGIN;

DROP TABLE registration_codes;
ALTER TABLE accounts DROP COLUMN phone, DROP COLUMN full_name;

COMMIT;
