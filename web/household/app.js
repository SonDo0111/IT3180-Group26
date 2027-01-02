const $ = (s) => document.querySelector(s);
const esc = (v) =>
    String(v ?? "").replace(
        /[&<>"']/g,
        (c) =>
            ({
                "&": "&amp;",
                "<": "&lt;",
                ">": "&gt;",
                '"': "&quot;",
                "'": "&#39;",
            })[c],
    );
const list = (d) =>
    Array.isArray(d) ? d : (d && (d.items || d.data || d.results)) || [];
const fd = (s) =>
    s ? String(s).slice(0, 10).split("-").reverse().join("/") : "";
const ft = (s) => {
    if (!s) return "";
    const str = String(s).trim();
    const iso = /^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2} UTC$/.test(str)
        ? str.replace(" ", "T").replace(" UTC", "Z")
        : str;
    const d = new Date(iso);
    if (Number.isNaN(d.getTime())) return fd(str) + " " + str.slice(11, 16);
    const parts = new Intl.DateTimeFormat("en-GB", {
        timeZone: "Asia/Ho_Chi_Minh",
        day: "2-digit",
        month: "2-digit",
        year: "numeric",
        hour: "2-digit",
        minute: "2-digit",
        hour12: false,
    }).formatToParts(d);
    const get = (t) => parts.find((p) => p.type === t)?.value || "";
    return `${get("day")}/${get("month")}/${get("year")} ${get("hour")}:${get("minute")}`;
};
const num = (v) =>
    v == null || v === "" ? "" : Number(v).toLocaleString("vi-VN");
let canEdit = false;
const app = $("#app");

const GEN = { Nam: "Nam", Nữ: "Nữ", Khác: "Khác" };
const normalizeGender = (g) => {
    const s = String(g || "")
        .trim()
        .toLowerCase();
    if (s === "nam") return "Nam";
    if (s === "nu" || s === "nữ") return "Nữ";
    if (s === "khac" || s === "khác") return "Khác";
    return g || "";
};
const EV = {
    TEMPORARY_STAY: "Tạm trú",
    TEMPORARY_ABSENCE: "Tạm vắng",
    BIRTH: "Khai sinh",
    MOVE_OUT: "Chuyển đi",
    DEATH: "Qua đời",
};
const TEMP = ["TEMPORARY_STAY", "TEMPORARY_ABSENCE"];

const HF = [
    {
        n: "apartment_code",
        l: "Số căn hộ (VD: 1205)",
        r: 1,
        p: "(0[6-9]|[12][0-9]|30)(0[1-9]|[1-9][0-9])",
        h: "4 chữ số: 2 số tầng (06-30) và 2 số thứ tự",
    },
    { n: "head_name", l: "Chủ hộ", r: 1 },
    {
        n: "area_m2",
        l: "Diện tích (m²)",
        t: "number",
        r: 1,
        step: "0.01",
        min: "0.01",
    },
    { n: "phone_number", l: "Số điện thoại", t: "tel", r: 1 },
    { n: "move_in_date", l: "Ngày bắt đầu cư trú", t: "date", r: 1 },
];
const RF = [
    { n: "full_name", l: "Họ và tên", r: 1 },
    { n: "birth_date", l: "Ngày sinh", t: "date", r: 1 },
    { n: "gender", l: "Giới tính", t: "select", o: GEN, r: 1 },
    {
        n: "relation_to_head",
        l: "Quan hệ với chủ hộ (VD: Chủ hộ, Vợ, Con)",
        r: 1,
    },
    {
        n: "cccd",
        l: "CCCD (12 số, bắt buộc từ 14 tuổi)",
        p: "[0-9]{12}",
        h: "Đúng 12 chữ số",
    },
];
const BF = [
    { n: "full_name", l: "Họ và tên", r: 1 },
    { n: "birth_date", l: "Ngày sinh", t: "date", r: 1 },
    { n: "gender", l: "Giới tính", t: "select", o: GEN, r: 1 },
    { n: "relation_to_head", l: "Quan hệ với chủ hộ (VD: Con)", r: 1 },
];
const EF = [
    {
        n: "type",
        l: "Loại sự kiện",
        t: "select",
        o: Object.fromEntries(
            Object.entries(EV).filter(([key]) => key !== "BIRTH"),
        ),
        r: 1,
    },
    { n: "start_date", l: "Ngày hiệu lực / bắt đầu", t: "date", r: 1 },
    { n: "end_date", l: "Ngày kết thúc", t: "date" },
    { n: "reason", l: "Lý do", t: "textarea" },
    { n: "permanent_address", l: "Địa chỉ thường trú" },
    { n: "destination_address", l: "Nơi đến" },
];

function toast(m, bad) {
    const t = $("#toast");
    t.textContent = m;
    t.className = "show" + (bad ? " bad" : "");
    clearTimeout(toast.h);
    toast.h = setTimeout(() => (t.className = ""), 3500);
}

const head = (t, x) =>
    `<div class="top"><h2>${esc(t)}</h2><div class="acts">${x || ""}</div></div>`;

function form(fs, v = {}, ro = []) {
    return fs
        .map((f) => {
            const val = v[f.n] ?? "";
            const a = `name="${f.n}" id="f_${f.n}"${f.r ? " required" : ""}${ro.includes(f.n) ? " readonly" : ""}`;
            let i;
            if (f.t === "select") {
                i = `<select ${a}><option value="">-- Chọn --</option>${Object.entries(
                    f.o,
                )
                    .map(
                        ([k, t]) =>
                            `<option value="${k}"${k === val ? " selected" : ""}>${t}</option>`,
                    )
                    .join("")}</select>`;
            } else if (f.t === "textarea") {
                i = `<textarea ${a} rows="3">${esc(val)}</textarea>`;
            } else {
                i = `<input type="${f.t || "text"}" ${a} value="${esc(String(val).slice(0, f.t === "date" ? 10 : 999))}"${f.step ? ` step="${f.step}"` : ""}${f.min ? ` min="${f.min}"` : ""}${f.p ? ` pattern="${f.p}" title="${f.h || ""}"` : ""}>`;
            }
            return `<label class="fld${f.t === "textarea" ? " full" : ""}" id="row_${f.n}"><span>${f.l}${f.r ? " *" : ""}</span>${i}</label>`;
        })
        .join("");
}

function collect(fm, fs) {
    const o = {};
    fs.forEach((f) => {
        const el = fm.elements[f.n];
        if (!el || el.closest(".hide")) return;
        const v = el.value.trim();
        if (v === "") return;
        o[f.n] = f.t === "number" ? Number(v) : v;
    });
    return o;
}

function bind(fm, fn) {
    fm.addEventListener("submit", async (e) => {
        e.preventDefault();
        const b = fm.querySelector("button[type=submit]");
        b.disabled = true;
        try {
            await fn();
        } catch (x) {
            toast(x.message, 1);
            b.disabled = false;
        }
    });
}

const actions = (back) =>
    `<div class="acts full"><a class="btn ghost" href="${back}">Hủy</a><button class="btn" type="submit">Lưu</button></div>`;

const hh = (c) => "#/h/" + encodeURIComponent(c);

const pill = (text, tone) =>
    `<span class="pill pill-${tone}">${esc(text)}</span>`;

async function vList() {
    const params = new URLSearchParams(location.hash.split("?")[1] || "");
    const q = params.get("q") || "";
    const status = params.get("status") || "";
    app.innerHTML =
        head(
            "Hộ khẩu",
            canEdit ? '<a class="btn" href="#/new">+ Thêm hộ</a>' : "",
        ) +
        `<form id="sf" class="bar"><input id="q" aria-label="Tìm căn hộ hoặc chủ hộ" placeholder="Tìm căn hộ hoặc chủ hộ..." value="${esc(q)}"><select id="status" aria-label="Trạng thái"><option value="">Tất cả trạng thái</option><option value="ACTIVE">Đang ở</option><option value="MOVED_OUT">Đã chuyển đi</option></select><button class="btn ghost" type="submit">Lọc</button></form><div id="tb" class="card"><p class="empty">Đang tải...</p></div>`;
    $("#status").value = status;
    $("#sf").onsubmit = (e) => {
        e.preventDefault();
        const next = new URLSearchParams();
        if ($("#q").value.trim()) next.set("q", $("#q").value.trim());
        if ($("#status").value) next.set("status", $("#status").value);
        location.hash = "#/" + (next.size ? "?" + next.toString() : "");
    };
    let d;
    try {
        d = list(await api.households({ q, status }));
    } catch (error) {
        if (error.status !== 404) throw error;
        d = [];
    }
    $("#tb").innerHTML = d.length
        ? `<div class="table-wrap"><table><thead><tr><th>Căn hộ</th><th>Chủ hộ</th><th>Tầng</th><th class="r">Diện tích (m²)</th><th>SĐT</th><th>Ngày vào</th><th>Trạng thái</th></tr></thead><tbody>${d
              .map(
                  (h) =>
                      `<tr><td><a href="${hh(h.apartment_code)}">${esc(h.apartment_code)}</a></td><td>${esc(h.head_name)}</td><td>${esc(h.floor)}</td><td class="r">${num(h.area_m2)}</td><td>${esc(h.phone_number)}</td><td>${fd(h.move_in_date)}</td><td>${h.status === "ACTIVE" ? pill("Đang ở", "ok") : pill("Chuyển đi", "muted")}</td></tr>`,
              )
              .join("")}</tbody></table></div>`
        : '<p class="empty">Không có hộ khẩu nào.</p>';
}

function vNew() {
    app.innerHTML =
        head("Thêm hộ khẩu") +
        `<form id="fm" class="card grid">${form(HF)}${actions("#/")}</form>`;
    bind($("#fm"), async () => {
        const b = collect($("#fm"), HF);
        b.floor = Number(b.apartment_code.slice(0, 2));
        await api.createHousehold(b);
        toast("Đã tạo hộ khẩu");
        location.hash = hh(b.apartment_code);
    });
}

async function vDetail(c) {
    const [h, rs, payments] = await Promise.all([
        api.household(c),
        canEdit ? api.residents(c, true) : Promise.resolve(null),
        api.payments(c),
    ]);
    const rl = rs ? list(rs).filter((r) => r.status === "RESIDING") : null;
    const archived = rs ? list(rs).filter((r) => r.status !== "RESIDING") : [];
    const editable = canEdit && h.status === "ACTIVE";
    const acts =
        (canEdit
            ? `<a class="btn ghost" href="${hh(c)}/history">Lịch sử</a>`
            : "") +
        (editable
            ? `<a class="btn" href="${hh(c)}/edit">Sửa</a><a class="btn ghost" href="${hh(c)}/move-out">Hộ chuyển đi</a>`
            : "") +
        (editable && rl.length > 1
            ? `<a class="btn ghost" href="${hh(c)}/split">Tách hộ</a>`
            : "");
    let res = "";
    if (canEdit) {
        res = `<div class="top"><h3>Nhân khẩu</h3>${editable ? `<div class="acts"><a class="btn sm" href="${hh(c)}/r/new">+ Thêm nhân khẩu</a><a class="btn sm ghost" href="${hh(c)}/birth">+ Khai sinh</a></div>` : ""}</div>`;
        res += rl
            ? rl.length
                ? `<table><thead><tr><th>Họ tên</th><th>Ngày sinh</th><th>Giới tính</th><th>Quan hệ</th><th>CCCD</th><th></th></tr></thead><tbody>${rl
                      .map(
                          (r) =>
                              `<tr><td>${esc(r.full_name)}</td><td>${fd(r.birth_date)}</td><td>${esc(GEN[r.gender] || r.gender)}</td><td>${esc(r.relation_to_head)}</td><td>${esc(r.cccd)}</td><td class="r"><a href="${hh(c)}/r/${encodeURIComponent(r.resident_id)}/edit">Sửa</a> · <a href="${hh(c)}/r/${encodeURIComponent(r.resident_id)}/events">Sự kiện</a></td></tr>`,
                      )
                      .join("")}</tbody></table>`
                : '<p class="empty">Chưa có nhân khẩu</p>'
            : '<p class="empty err">Không tải được danh sách nhân khẩu</p>';
    }
    app.innerHTML =
        head(
            "Hộ " + h.apartment_code,
            '<a class="btn ghost" href="#/">← Danh sách</a>' + acts,
        ) +
        `<div class="card"><dl><dt>Số căn hộ</dt><dd>${esc(h.apartment_code)}</dd><dt>Tầng</dt><dd>${esc(h.floor)}</dd><dt>Chủ hộ</dt><dd>${esc(h.head_name)}</dd><dt>Diện tích</dt><dd>${num(h.area_m2)} m²</dd><dt>Số điện thoại</dt><dd>${esc(h.phone_number) || "—"}</dd><dt>Ngày vào</dt><dd>${fd(h.move_in_date) || "—"}</dd>${h.move_out_date ? `<dt>Ngày chuyển đi</dt><dd>${fd(h.move_out_date)}</dd>` : ""}<dt>Số dư cấn trừ</dt><dd>${num(h.credit_balance_vnd ?? 0)} đ</dd><dt>Trạng thái</dt><dd>${h.status === "ACTIVE" ? pill("Đang ở", "ok") : pill("Chuyển đi", "muted")}</dd></dl></div>` +
        (canEdit ? `<div class="card">${res}</div>` : "") +
        (archived.length
            ? `<div class="card"><h3>Đã chuyển đi / qua đời</h3><ul>${archived
                  .map(
                      (r) =>
                          `<li>${esc(r.full_name)} ${r.status === "DECEASED" ? pill("Qua đời", "err") : pill("Chuyển đi", "muted")} · <a href="${hh(c)}/r/${encodeURIComponent(r.resident_id)}/events">Lịch sử</a></li>`,
                  )
                  .join("")}</ul></div>`
            : "") +
        `<div class="card"><h3>Lịch sử đóng phí</h3>${
            payments.length
                ? `<div class="table-wrap"><table><thead><tr><th>Biên lai</th><th>Kỳ</th><th class="r">Thực thu</th><th>Thời điểm</th><th>Người thu</th><th>Trạng thái</th></tr></thead><tbody>${payments
                      .map(
                          (p) =>
                              `<tr><td>#${esc(p.id)}</td><td>${esc(p.period)}</td><td class="r">${num(p.amount_vnd)} đ</td><td>${ft(p.recorded_at)}</td><td>${esc(p.recorded_by)}</td><td>${p.status === "VOIDED" ? pill("Đã hủy", "err") : pill("Hiệu lực", "ok")}</td></tr>`,
                      )
                      .join("")}</tbody></table></div>`
                : '<p class="empty">Chưa có thanh toán.</p>'
        }</div>`;
}

async function vEdit(c) {
    const h = await api.household(c);
    app.innerHTML =
        head("Sửa hộ " + c) +
        `<form id="fm" class="card grid">${form(HF, h, ["apartment_code"])}${actions(hh(c))}</form>`;
    bind($("#fm"), async () => {
        const b = collect($("#fm"), HF);
        b.floor = Number(b.apartment_code.slice(0, 2));
        await api.updateHousehold(c, b);
        toast("Đã cập nhật hộ khẩu");
        location.hash = hh(c);
    });
}

async function vMoveOut(c) {
    const h = await api.household(c);
    if (h.status !== "ACTIVE") return vDetail(c);
    const fields = [
        { n: "move_out_date", l: "Ngày chuyển đi", t: "date", r: 1 },
        { n: "reason", l: "Lý do", t: "textarea", r: 1 },
    ];
    app.innerHTML =
        head("Hộ " + c + " chuyển đi") +
        `<form id="fm" class="card grid">${form(fields)}${actions(hh(c))}</form>`;
    const fm = $("#fm");
    bind(fm, async () => {
        const body = collect(fm, fields);
        try {
            await api.moveOut(c, body);
        } catch (error) {
            const debt = error.data?.outstanding_vnd;
            if (error.status !== 409 || !Number.isSafeInteger(debt))
                throw error;
            if (
                !(await askConfirmation(
                    `Hộ còn nợ ${num(debt)} đ. Xác nhận vẫn ghi nhận chuyển đi?`,
                ))
            ) {
                fm.querySelector("button[type=submit]").disabled = false;
                return;
            }
            await api.moveOut(c, { ...body, confirmed_debt_vnd: debt });
        }
        toast("Đã ghi nhận hộ chuyển đi");
        location.hash = hh(c);
    });
}

async function vSplit(c) {
    const [household, residents] = await Promise.all([
        api.household(c),
        api.residents(c),
    ]);
    if (household.status !== "ACTIVE" || residents.length < 2)
        return vDetail(c);
    const choices = Object.fromEntries(
        residents.map((r) => [r.resident_id, esc(r.full_name)]),
    );
    const fields = [
        ...HF.filter((f) => f.n !== "head_name"),
        {
            n: "new_head_resident_id",
            l: "Chủ hộ mới",
            t: "select",
            o: choices,
            r: 1,
        },
        {
            n: "remaining_head_resident_id",
            l: "Chủ hộ ở lại (nếu chủ hộ hiện tại chuyển đi)",
            t: "select",
            o: choices,
        },
    ];
    app.innerHTML =
        head("Tách hộ " + c) +
        `<form id="fm" class="card grid">${form(fields)}<fieldset class="full"><legend>Nhân khẩu chuyển sang hộ mới</legend>${residents
            .map(
                (r) =>
                    `<label><input type="checkbox" name="resident_ids" value="${esc(r.resident_id)}"> ${esc(r.full_name)}</label>`,
            )
            .join(" ")}</fieldset>${actions(hh(c))}</form>`;
    const fm = $("#fm");
    const syncSplitHeads = () => {
        const checked = new Set(
            Array.from(
                fm.querySelectorAll('input[name="resident_ids"]:checked'),
            ).map((el) => el.value),
        );
        const newHead = $("#f_new_head_resident_id");
        const remHead = $("#f_remaining_head_resident_id");
        const prevNew = newHead.value;
        const prevRem = remHead.value;
        const movingList = residents.filter((r) =>
            checked.has(String(r.resident_id)),
        );
        const stayingList = residents.filter(
            (r) => !checked.has(String(r.resident_id)),
        );
        newHead.innerHTML =
            '<option value="">-- Chọn --</option>' +
            movingList
                .map(
                    (r) =>
                        `<option value="${r.resident_id}">${esc(r.full_name)}</option>`,
                )
                .join("");
        remHead.innerHTML =
            '<option value="">-- Chọn --</option>' +
            stayingList
                .map(
                    (r) =>
                        `<option value="${r.resident_id}">${esc(r.full_name)}</option>`,
                )
                .join("");
        if (movingList.some((r) => String(r.resident_id) === prevNew))
            newHead.value = prevNew;
        if (stayingList.some((r) => String(r.resident_id) === prevRem))
            remHead.value = prevRem;
    };
    fm.querySelectorAll('input[name="resident_ids"]').forEach((cb) =>
        cb.addEventListener("change", syncSplitHeads),
    );
    syncSplitHeads();
    bind(fm, async () => {
        const body = collect(fm, fields);
        body.floor = Number(body.apartment_code.slice(0, 2));
        body.resident_ids = new FormData(fm).getAll("resident_ids").map(Number);
        body.new_head_resident_id = Number(body.new_head_resident_id);
        if (body.remaining_head_resident_id)
            body.remaining_head_resident_id = Number(
                body.remaining_head_resident_id,
            );
        await api.split(c, body);
        toast("Đã tách hộ");
        location.hash = hh(body.apartment_code);
    });
}

async function vHist(c) {
    const d = list(await api.history(c));
    app.innerHTML =
        head(
            "Lịch sử hộ " + c,
            `<a class="btn ghost" href="${hh(c)}">← Quay lại</a>`,
        ) +
        `<div class="card">${
            d.length
                ? `<table><thead><tr><th>Thời gian</th><th>Người thực hiện</th><th>Nội dung thay đổi</th><th class="r">Diện tích cũ</th><th class="r">Diện tích mới</th></tr></thead><tbody>${d
                      .map(
                          (e) =>
                              `<tr><td>${ft(e.changed_at)}</td><td>${esc(e.changed_by)}</td><td>${esc(e.summary)}</td><td class="r">${num(e.old_area_m2)}</td><td class="r">${num(e.new_area_m2)}</td></tr>`,
                      )
                      .join("")}</tbody></table>`
                : '<p class="empty">Chưa có thay đổi nào</p>'
        }</div>`;
}

function vResNew(c) {
    app.innerHTML =
        head("Thêm nhân khẩu — hộ " + c) +
        `<form id="fm" class="card grid">${form(RF)}${actions(hh(c))}</form>`;
    bind($("#fm"), async () => {
        await api.addResident(c, collect($("#fm"), RF));
        toast("Đã thêm nhân khẩu");
        location.hash = hh(c);
    });
}

function vBirth(c) {
    app.innerHTML =
        head("Khai sinh — hộ " + c) +
        `<form id="fm" class="card grid">${form(BF)}${actions(hh(c))}</form>`;
    bind($("#fm"), async () => {
        await api.birth(c, collect($("#fm"), BF));
        toast("Đã ghi nhận khai sinh");
        location.hash = hh(c);
    });
}

async function findRes(c, id) {
    const r = list(await api.residents(c, true)).find(
        (x) => String(x.resident_id) === String(id),
    );
    if (!r) throw new ApiErr(404, "Không tìm thấy nhân khẩu");
    return r;
}

async function vResEdit(c, id) {
    const r = await findRes(c, id);
    const normalized = { ...r, gender: normalizeGender(r.gender) };
    app.innerHTML =
        head("Sửa nhân khẩu — " + r.full_name) +
        `<form id="fm" class="card grid">${form(RF, normalized)}${actions(hh(c))}</form>`;
    bind($("#fm"), async () => {
        await api.updateResident(id, collect($("#fm"), RF));
        toast("Đã cập nhật nhân khẩu");
        location.hash = hh(c);
    });
}

async function vEvents(c, id) {
    const [r, ev, residents] = await Promise.all([
        findRes(c, id),
        api.events(id),
        api.residents(c),
    ]);
    const headChoices = Object.fromEntries(
        residents
            .filter((x) => String(x.resident_id) !== id)
            .map((x) => [String(x.resident_id), esc(x.full_name)]),
    );
    const fields = [
        ...EF,
        {
            n: "new_head_resident_id",
            l: "Chủ hộ mới (khi chủ hộ chuyển đi hoặc mất)",
            t: "select",
            o: headChoices,
        },
    ];
    const d = list(ev);
    app.innerHTML =
        head(
            "Sự kiện — " + r.full_name,
            `<a class="btn ghost" href="${hh(c)}">← Quay lại</a>`,
        ) +
        `<div class="card">${
            d.length
                ? `<table><thead><tr><th>Loại</th><th>Bắt đầu</th><th>Kết thúc</th><th>Trạng thái</th><th>Ghi chú</th><th>Người thực hiện</th></tr></thead><tbody>${d
                      .map((e) => {
                          const details = [
                              e.note,
                              e.permanent_address
                                  ? `Thường trú: ${e.permanent_address}`
                                  : "",
                              e.destination_address
                                  ? `Nơi đến: ${e.destination_address}`
                                  : "",
                          ]
                              .filter(Boolean)
                              .join(" · ");
                          return `<tr><td>${esc(EV[e.type] || e.type)}</td><td>${fd(e.start_date)}</td><td>${fd(e.end_date)}</td><td>${e.status ? (e.status === "ENDED" ? "Đã kết thúc" : "Còn hiệu lực") : "—"}</td><td>${esc(details || "—")}</td><td>${esc(e.recorded_by)}</td></tr>`;
                      })
                      .join("")}</tbody></table>`
                : '<p class="empty">Chưa có sự kiện nào</p>'
        }</div>` +
        (r.status === "RESIDING"
            ? `<h3>Ghi nhận sự kiện mới</h3><form id="fm" class="card grid">${form(fields)}<div class="acts full"><button class="btn" type="submit">Ghi nhận</button></div></form>`
            : "");
    if (r.status !== "RESIDING") return;
    const t = $("#f_type");
    const field = (name, visible, required = visible) => {
        $(`#row_${name}`).classList.toggle("hide", !visible);
        $(`#f_${name}`).required = required;
    };
    const sync = () => {
        const temporary = TEMP.includes(t.value);
        field("end_date", temporary);
        field("reason", temporary);
        field("permanent_address", t.value === "TEMPORARY_STAY");
        field(
            "destination_address",
            t.value === "TEMPORARY_ABSENCE" || t.value === "MOVE_OUT",
        );
        field(
            "new_head_resident_id",
            t.value === "MOVE_OUT" || t.value === "DEATH",
            false,
        );
    };
    t.onchange = sync;
    sync();
    bind($("#fm"), async () => {
        const body = collect($("#fm"), fields);
        if (body.new_head_resident_id)
            body.new_head_resident_id = Number(body.new_head_resident_id);
        await api.addEvent(id, body);
        toast("Đã ghi nhận sự kiện");
        route();
    });
}

const R = [
    [/^\/$/, vList],
    [/^\/new$/, vNew],
    [/^\/h\/([^/]+)$/, vDetail],
    [/^\/h\/([^/]+)\/edit$/, vEdit],
    [/^\/h\/([^/]+)\/move-out$/, vMoveOut],
    [/^\/h\/([^/]+)\/split$/, vSplit],
    [/^\/h\/([^/]+)\/history$/, vHist],
    [/^\/h\/([^/]+)\/r\/new$/, vResNew],
    [/^\/h\/([^/]+)\/birth$/, vBirth],
    [/^\/h\/([^/]+)\/r\/([^/]+)\/edit$/, vResEdit],
    [/^\/h\/([^/]+)\/r\/([^/]+)\/events$/, vEvents],
];

async function route() {
    const p = location.hash.slice(1).split("?")[0] || "/";
    if (!canEdit && !/^\/$|^\/h\/[^/]+$/.test(p)) {
        location.hash = "#/";
        return;
    }
    for (const [re, fn] of R) {
        const m = p.match(re);
        if (!m) continue;
        app.innerHTML = '<p class="empty">Đang tải...</p>';
        try {
            await fn(...m.slice(1).map(decodeURIComponent));
        } catch (e) {
            app.innerHTML =
                head("Có lỗi xảy ra") +
                `<p class="err">${esc(e.message)}</p><a class="btn ghost" href="#/">Về danh sách</a>`;
        }
        return;
    }
    location.hash = "#/";
}

$("#out").onclick = async () => {
    try {
        await api.logout();
    } catch (e) {}
    sessionStorage.clear();
    location.href = "/login.html";
};
api.me()
    .then(({ role }) => {
        canEdit = role === "BQT";
        $("#role").textContent = canEdit ? "BQT" : "Thủ quỹ";
        $("#role").hidden = false;
        if (!canEdit && $("#nav-residency")) $("#nav-residency").hidden = true;
        window.addEventListener("hashchange", route);
        return route();
    })
    .catch((error) => {
        app.textContent = error.message;
    });
