BEGIN;

-- ==============================================================================
-- Bang temporary_residency_records (US-05: Ghi nhan tam tru / tam vang)
-- ==============================================================================
CREATE TABLE temporary_residency_records (
    id                  BIGINT      GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    resident_id         BIGINT      NOT NULL REFERENCES residents(id) ON DELETE RESTRICT,
    record_type         VARCHAR(24) NOT NULL,
    start_date          DATE        NOT NULL,
    end_date            DATE        NOT NULL,
    reason              TEXT        NOT NULL,
    permanent_address   TEXT        NULL,
    destination_address TEXT        NULL,
    recorded_by         VARCHAR(64) NOT NULL,
    created_at          TIMESTAMPTZ NOT NULL DEFAULT NOW(),

    -- Loai bien dong chi gom Tam tru (TEMPORARY_STAY) va Tam vang (TEMPORARY_ABSENCE)
    CONSTRAINT chk_temp_residency_type
        CHECK (record_type IN ('TEMPORARY_STAY', 'TEMPORARY_ABSENCE')),

    -- US-05 AC #2: Thoi gian ket thuc khong duoc som hon thoi gian bat dau
    CONSTRAINT chk_temp_residency_date_range
        CHECK (end_date >= start_date),

    -- Ly do khong duoc de trong
    CONSTRAINT chk_temp_residency_reason_not_blank
        CHECK (BTRIM(reason) <> ''),

    -- US-05 AC #4: Tam tru bat buoc co dia chi thuong tru; Tam vang bat buoc co noi den
    CONSTRAINT chk_temp_residency_required_address
        CHECK (
            (record_type = 'TEMPORARY_STAY'
                AND permanent_address IS NOT NULL
                AND BTRIM(permanent_address) <> '')
            OR
            (record_type = 'TEMPORARY_ABSENCE'
                AND destination_address IS NOT NULL
                AND BTRIM(destination_address) <> '')
        )
);

CREATE INDEX idx_temp_residency_resident_type_dates
    ON temporary_residency_records (resident_id, record_type, start_date, end_date);

CREATE INDEX idx_temp_residency_end_date
    ON temporary_residency_records (end_date);

COMMIT;
