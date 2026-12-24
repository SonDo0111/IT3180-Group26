BEGIN;
CREATE EXTENSION IF NOT EXISTS btree_gist;

CREATE TABLE contribution_campaigns (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    name VARCHAR(160) NOT NULL CHECK (btrim(name) <> ''),
    start_date DATE NOT NULL,
    end_date DATE NOT NULL CHECK (end_date >= start_date),
    suggested_vnd BIGINT CHECK (suggested_vnd > 0),
    partner VARCHAR(160) NOT NULL CHECK (btrim(partner) <> ''),
    state VARCHAR(12) NOT NULL DEFAULT 'AUTO' CHECK (state IN ('AUTO','CLOSED','REOPENED')),
    created_by VARCHAR(64) NOT NULL,
    created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    EXCLUDE USING gist (lower(name) WITH =, daterange(start_date, end_date, '[]') WITH &&)
);

-- Đóng góp ghi sổ riêng, không tạo dòng thông báo phí hoặc tăng công nợ.
CREATE TABLE contribution_receipts (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    campaign_id BIGINT NOT NULL REFERENCES contribution_campaigns(id),
    apartment_code CHAR(4) NOT NULL REFERENCES households(apartment_code),
    head_name VARCHAR(128) NOT NULL,
    amount_vnd BIGINT NOT NULL CHECK (amount_vnd > 0),
    recorded_by VARCHAR(64) NOT NULL,
    recorded_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    request_id UUID NOT NULL UNIQUE
);
CREATE INDEX idx_contribution_receipts_campaign
    ON contribution_receipts(campaign_id, recorded_at, id);
COMMIT;
