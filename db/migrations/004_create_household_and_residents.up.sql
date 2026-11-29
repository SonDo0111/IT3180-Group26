BEGIN;

-- Ho tro tim kiem tieng Viet khong dau (US-11 AC #5)
CREATE EXTENSION IF NOT EXISTS unaccent;

-- ==============================================================================
-- 1. Bang households (US-03: Ho so ho gia dinh)
-- ==============================================================================
CREATE TABLE households (
    apartment_code     CHAR(4)       PRIMARY KEY,
    floor              SMALLINT      NOT NULL,
    area_m2            NUMERIC(8, 2) NOT NULL,
    head_name          VARCHAR(128)  NOT NULL,
    phone_number       VARCHAR(20)   NOT NULL,
    move_in_date       DATE          NOT NULL,
    status             VARCHAR(20)   NOT NULL DEFAULT 'ACTIVE',
    credit_balance_vnd BIGINT        NOT NULL DEFAULT 0,
    created_at         TIMESTAMPTZ   NOT NULL DEFAULT NOW(),
    updated_at         TIMESTAMPTZ   NOT NULL DEFAULT NOW(),

    -- So can ho: 2 chu so tang (06-30) + 2 chu so thu tu (01-99)
    CONSTRAINT chk_households_apartment_code
        CHECK (apartment_code ~ '^(0[6-9]|[12][0-9]|30)(0[1-9]|[1-9][0-9])$'),
    CONSTRAINT chk_households_floor
        CHECK (floor BETWEEN 6 AND 30 AND floor = SUBSTRING(apartment_code, 1, 2)::SMALLINT),
    CONSTRAINT chk_households_area_positive
        CHECK (area_m2 > 0),
    CONSTRAINT chk_households_head_name_trimmed
        CHECK (BTRIM(head_name) <> '' AND head_name = BTRIM(head_name)),
    CONSTRAINT chk_households_status
        CHECK (status IN ('ACTIVE', 'MOVED_OUT')),
    CONSTRAINT chk_households_credit_balance_non_negative
        CHECK (credit_balance_vnd >= 0)
);

CREATE INDEX idx_households_status
    ON households (status);

-- ==============================================================================
-- 2. Bang household_change_logs (US-03 AC #6: Lich su thay doi ho)
-- ==============================================================================
CREATE TABLE household_change_logs (
    id                    BIGINT        GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    apartment_code        CHAR(4)       NOT NULL REFERENCES households(apartment_code) ON DELETE RESTRICT,
    changed_by_account_id BIGINT        NULL REFERENCES accounts(id) ON DELETE SET NULL,
    old_area_m2           NUMERIC(8, 2) NOT NULL,
    new_area_m2           NUMERIC(8, 2) NOT NULL,
    summary               TEXT          NOT NULL,
    changed_at            TIMESTAMPTZ   NOT NULL DEFAULT NOW()
);

CREATE INDEX idx_household_change_logs_apartment
    ON household_change_logs (apartment_code, changed_at DESC);

-- ==============================================================================
-- 3. Bang residents (US-04: Nhan khau trong ho)
-- ==============================================================================
CREATE TABLE residents (
    id               BIGINT       GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    apartment_code   CHAR(4)      NOT NULL REFERENCES households(apartment_code) ON DELETE RESTRICT,
    full_name        VARCHAR(128) NOT NULL,
    birth_date       DATE         NOT NULL,
    gender           VARCHAR(16)  NOT NULL,
    relation_to_head VARCHAR(32)  NOT NULL,
    cccd             CHAR(12)     NULL,
    status           VARCHAR(20)  NOT NULL DEFAULT 'RESIDING',
    created_at       TIMESTAMPTZ  NOT NULL DEFAULT NOW(),
    updated_at       TIMESTAMPTZ  NOT NULL DEFAULT NOW(),

    CONSTRAINT chk_residents_full_name_trimmed
        CHECK (BTRIM(full_name) <> '' AND full_name = BTRIM(full_name)),
    CONSTRAINT chk_residents_birth_date_not_future
        CHECK (birth_date <= CURRENT_DATE),
    CONSTRAINT chk_residents_cccd_format
        CHECK (cccd IS NULL OR cccd ~ '^[0-9]{12}$'),
    CONSTRAINT chk_residents_status
        CHECK (status IN ('RESIDING', 'MOVED_OUT', 'DECEASED'))
);

-- CCCD duy nhat khi duoc khai bao (cho phep NULL voi tre em < 14 tuoi)
CREATE UNIQUE INDEX uq_residents_cccd
    ON residents (cccd)
    WHERE cccd IS NOT NULL;

-- Moi ho chi co toi da 1 Chu ho dang cu tru (US-04 AC #6)
CREATE UNIQUE INDEX uq_residents_one_head_per_household
    ON residents (apartment_code)
    WHERE status = 'RESIDING'
      AND LOWER(BTRIM(relation_to_head)) IN ('chu ho', 'chủ hộ', 'chuho');

CREATE INDEX idx_residents_apartment_code
    ON residents (apartment_code);

COMMIT;
