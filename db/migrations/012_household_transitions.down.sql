BEGIN;
DROP TABLE resident_household_transfers;
DROP TRIGGER trg_temporary_residency_apartment ON temporary_residency_records;
DROP FUNCTION snapshot_temporary_residency_apartment();
ALTER TABLE temporary_residency_records DROP COLUMN apartment_code;
ALTER TABLE households DROP COLUMN move_out_date;
COMMIT;
