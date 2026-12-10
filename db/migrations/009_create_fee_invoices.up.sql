BEGIN;

CREATE TABLE invoices (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    apartment_code CHAR(4) NOT NULL REFERENCES households(apartment_code),
    period_start DATE NOT NULL CHECK (EXTRACT(DAY FROM period_start) = 1),
    due_date DATE NOT NULL CHECK (due_date = period_start + 9),
    area_m2_at_issue NUMERIC(8,2) NOT NULL CHECK (area_m2_at_issue > 0),
    occupied_days SMALLINT NOT NULL,
    period_days SMALLINT NOT NULL CHECK (period_days BETWEEN 28 AND 31),
    total_vnd BIGINT NOT NULL CHECK (total_vnd >= 0),
    issued_by TEXT NOT NULL,
    issued_at TIMESTAMPTZ NOT NULL DEFAULT clock_timestamp(),
    UNIQUE (apartment_code, period_start),
    CHECK (occupied_days BETWEEN 1 AND period_days)
);

CREATE INDEX idx_invoices_period ON invoices(period_start, apartment_code);

CREATE TABLE invoice_lines (
    invoice_id BIGINT NOT NULL REFERENCES invoices(id),
    fee_id BIGINT NOT NULL REFERENCES fee_items(id),
    fee_name TEXT NOT NULL,
    calculation TEXT NOT NULL CHECK (calculation IN ('AREA','FIXED')),
    unit_price_vnd BIGINT NOT NULL CHECK (unit_price_vnd > 0),
    amount_vnd BIGINT NOT NULL CHECK (amount_vnd >= 0),
    PRIMARY KEY (invoice_id, fee_id)
);

COMMIT;
