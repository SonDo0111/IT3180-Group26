BEGIN;

CREATE TABLE fee_items (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name TEXT NOT NULL CHECK (length(btrim(name)) BETWEEN 1 AND 120),
    name_key TEXT NOT NULL UNIQUE CHECK (name_key <> ''),
    kind TEXT NOT NULL CHECK (kind IN ('SERVICE', 'MANAGEMENT', 'OTHER')),
    category TEXT NOT NULL CHECK (category IN ('MANDATORY', 'VOLUNTARY')),
    cycle TEXT NOT NULL CHECK (cycle IN ('MONTHLY', 'CAMPAIGN')),
    calculation TEXT NOT NULL CHECK (calculation IN ('AREA', 'VEHICLE', 'FIXED')),
    unit_price_vnd BIGINT NOT NULL CHECK (unit_price_vnd > 0),
    active BOOLEAN NOT NULL DEFAULT TRUE,
    CHECK (kind <> 'SERVICE' OR unit_price_vnd BETWEEN 2500 AND 16500),
    CHECK (kind <> 'MANAGEMENT' OR unit_price_vnd >= 7000),
    CHECK (kind = 'OTHER' OR (category='MANDATORY' AND cycle='MONTHLY' AND calculation='AREA'))
);

CREATE UNIQUE INDEX uq_fee_items_standard_kind ON fee_items(kind) WHERE kind <> 'OTHER';

CREATE TABLE fee_price_history (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    fee_id BIGINT NOT NULL REFERENCES fee_items(id),
    old_unit_price_vnd BIGINT NOT NULL CHECK (old_unit_price_vnd > 0),
    new_unit_price_vnd BIGINT NOT NULL CHECK (new_unit_price_vnd > 0),
    effective_at TIMESTAMPTZ NOT NULL,
    changed_by TEXT NOT NULL CHECK (btrim(changed_by) <> '')
);

CREATE INDEX idx_fee_price_history_fee ON fee_price_history(fee_id, id DESC);

-- Hai khoản thu mặc định có ngay sau khi chạy migration, kể cả khi không nạp seed demo.
INSERT INTO fee_items(name, name_key, kind, category, cycle, calculation, unit_price_vnd)
VALUES ('Phí dịch vụ chung cư', 'phi dich vu chung cu', 'SERVICE', 'MANDATORY', 'MONTHLY', 'AREA', 6000),
       ('Phí quản lý chung cư', 'phi quan ly chung cu', 'MANAGEMENT', 'MANDATORY', 'MONTHLY', 'AREA', 7000);

COMMIT;
