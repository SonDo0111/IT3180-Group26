BEGIN;

-- ==============================================================================
-- Bang resident_lifecycle_events (US-17: Khai sinh, Chuyen di, Qua doi)
-- ==============================================================================
CREATE TABLE resident_lifecycle_events (
    id                  BIGINT      GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    resident_id         BIGINT      NOT NULL REFERENCES residents(id) ON DELETE RESTRICT,
    apartment_code      CHAR(4)     NOT NULL REFERENCES households(apartment_code) ON DELETE RESTRICT,
    event_type          VARCHAR(24) NOT NULL,
    event_date          DATE        NOT NULL,
    destination_address TEXT        NULL,
    note                TEXT        NULL,
    recorded_by         VARCHAR(64) NOT NULL,
    created_at          TIMESTAMPTZ NOT NULL DEFAULT NOW(),

    -- Loai bien dong sinh hoc / cu tru cua nhan khau (US-17)
    CONSTRAINT chk_resident_lifecycle_event_type
        CHECK (event_type IN ('BIRTH', 'MOVE_OUT', 'DEATH')),

    -- US-17 AC #1: Chuyen di bat buoc co noi chuyen den
    CONSTRAINT chk_resident_lifecycle_move_out_destination
        CHECK (
            event_type <> 'MOVE_OUT'
            OR (destination_address IS NOT NULL AND BTRIM(destination_address) <> '')
        )
);

CREATE INDEX idx_resident_lifecycle_events_resident
    ON resident_lifecycle_events (resident_id, event_date DESC);

CREATE INDEX idx_resident_lifecycle_events_apartment
    ON resident_lifecycle_events (apartment_code, event_date DESC);

COMMIT;
