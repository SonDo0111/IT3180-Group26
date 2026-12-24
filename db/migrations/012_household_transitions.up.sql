BEGIN;
ALTER TABLE households ADD COLUMN move_out_date DATE,
    ADD CONSTRAINT chk_household_move_out_date
        CHECK (move_out_date IS NULL OR (status = 'MOVED_OUT' AND move_out_date >= move_in_date));

-- Lưu căn hộ lúc khai báo để lịch sử vẫn đúng sau khi tách hộ.
ALTER TABLE temporary_residency_records ADD COLUMN apartment_code CHAR(4)
    REFERENCES households(apartment_code);
UPDATE temporary_residency_records t SET apartment_code=r.apartment_code
    FROM residents r WHERE t.resident_id=r.id;
CREATE FUNCTION snapshot_temporary_residency_apartment() RETURNS trigger
LANGUAGE plpgsql AS $$
BEGIN
    IF NEW.apartment_code IS NULL THEN
        SELECT apartment_code INTO NEW.apartment_code FROM residents WHERE id=NEW.resident_id;
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER trg_temporary_residency_apartment BEFORE INSERT ON temporary_residency_records
    FOR EACH ROW EXECUTE FUNCTION snapshot_temporary_residency_apartment();
ALTER TABLE temporary_residency_records ALTER COLUMN apartment_code SET NOT NULL;

CREATE TABLE resident_household_transfers (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    resident_id BIGINT NOT NULL REFERENCES residents(id),
    source_apartment CHAR(4) NOT NULL REFERENCES households(apartment_code),
    target_apartment CHAR(4) NOT NULL REFERENCES households(apartment_code),
    transfer_date DATE NOT NULL,
    recorded_by VARCHAR(64) NOT NULL,
    CHECK (source_apartment <> target_apartment)
);
CREATE INDEX idx_resident_transfers_date
    ON resident_household_transfers(resident_id, transfer_date, id);
COMMIT;
