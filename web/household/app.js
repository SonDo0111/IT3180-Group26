const $ = (s) => document.querySelector(s);
const esc = (v) =>
    String(v ?? '').replace(
        /[&<>"']/g,
        (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]
    );
const list = (d) => (Array.isArray(d) ? d : (d && (d.items || d.data || d.results)) || []);
const fd = (s) => (s ? String(s).slice(0, 10).split('-').reverse().join('/') : '');
const ft = (s) => (s ? fd(s) + ' ' + String(s).slice(11, 16) : '');
const num = (v) => (v == null || v === '' ? '' : Number(v).toLocaleString('vi-VN'));

const role = sessionStorage.getItem('role');
const canEdit = role !== 'THU_QUY';
const app = $('#app');

const GEN = { MALE: 'Nam', FEMALE: 'Nữ', OTHER: 'Khác' };
const EV = {
    TEMP_RESIDENCE: 'Tạm trú',
    TEMP_ABSENCE: 'Tạm vắng',
    MOVE_OUT: 'Chuyển đi',
    DEATH: 'Qua đời'
};
const TEMP = ['TEMP_RESIDENCE', 'TEMP_ABSENCE'];

const HF = [
    { n: 'code', l: 'Mã hộ', r: 1 },
    { n: 'head_name', l: 'Chủ hộ', r: 1 },
    { n: 'address', l: 'Căn hộ / Địa chỉ', r: 1 },
    { n: 'area_m2', l: 'Diện tích (m²)', t: 'number', r: 1, step: '0.01', min: '0' },
    { n: 'phone', l: 'Số điện thoại', t: 'tel' }
];
const RF = [
    { n: 'full_name', l: 'Họ và tên', r: 1 },
    { n: 'dob', l: 'Ngày sinh', t: 'date', r: 1 },
    { n: 'gender', l: 'Giới tính', t: 'select', o: GEN, r: 1 },
    { n: 'id_number', l: 'CCCD / CMND' },
    { n: 'relationship', l: 'Quan hệ với chủ hộ', r: 1 },
    { n: 'phone', l: 'Số điện thoại', t: 'tel' }
];
const BF = [
    { n: 'full_name', l: 'Họ và tên', r: 1 },
    { n: 'dob', l: 'Ngày sinh', t: 'date', r: 1 },
    { n: 'gender', l: 'Giới tính', t: 'select', o: GEN, r: 1 }
];
const EF = [
    { n: 'type', l: 'Loại sự kiện', t: 'select', o: EV, r: 1 },
    { n: 'start_date', l: 'Ngày hiệu lực / bắt đầu', t: 'date', r: 1 },
    { n: 'end_date', l: 'Ngày kết thúc', t: 'date' },
    { n: 'note', l: 'Ghi chú', t: 'textarea' }
];

function toast(m, bad) {
    const t = $('#toast');
    t.textContent = m;
    t.className = 'show' + (bad ? ' bad' : '');
    clearTimeout(toast.h);
    toast.h = setTimeout(() => (t.className = ''), 3500);
}

const head = (t, x) =>
    `<div class="top"><h2>${esc(t)}</h2><div class="acts">${x || ''}</div></div>`;

function form(fs, v = {}, ro = []) {
    return fs
        .map((f) => {
            const val = v[f.n] ?? '';
            const a = `name="${f.n}" id="f_${f.n}"${f.r ? ' required' : ''}${ro.includes(f.n) ? ' readonly' : ''}`;
            let i;
            if (f.t === 'select') {
                i = `<select ${a}><option value="">-- Chọn --</option>${Object.entries(f.o)
                    .map(([k, t]) => `<option value="${k}"${k === val ? ' selected' : ''}>${t}</option>`)
                    .join('')}</select>`;
            } else if (f.t === 'textarea') {
                i = `<textarea ${a} rows="3">${esc(val)}</textarea>`;
            } else {
                i = `<input type="${f.t || 'text'}" ${a} value="${esc(String(val).slice(0, f.t === 'date' ? 10 : 999))}"${f.step ? ` step="${f.step}"` : ''}${f.min ? ` min="${f.min}"` : ''}>`;
            }
            return `<label class="fld${f.t === 'textarea' ? ' full' : ''}" id="row_${f.n}"><span>${f.l}${f.r ? ' *' : ''}</span>${i}</label>`;
        })
        .join('');
}

function collect(fm, fs) {
    const o = {};
    fs.forEach((f) => {
        const el = fm.elements[f.n];
        if (!el || el.closest('.hide')) return;
        const v = el.value.trim();
        if (v === '') return;
        o[f.n] = f.t === 'number' ? Number(v) : v;
    });
    return o;
}

function bind(fm, fn) {
    fm.addEventListener('submit', async (e) => {
        e.preventDefault();
        const b = fm.querySelector('button[type=submit]');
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

const hh = (c) => '#/h/' + encodeURIComponent(c);

async function vList() {
    const q = new URLSearchParams(location.hash.split('?')[1] || '').get('q') || '';
    app.innerHTML =
        head('Danh sách hộ khẩu', canEdit ? '<a class="btn" href="#/new">+ Thêm hộ</a>' : '') +
        `<form id="sf" class="bar"><input id="q" placeholder="Tìm theo mã hộ, chủ hộ, địa chỉ" value="${esc(q)}"><button class="btn" type="submit">Tìm</button></form><div id="tb" class="card"><p class="empty">Đang tải...</p></div>`;
    $('#sf').onsubmit = (e) => {
        e.preventDefault();
        const v = $('#q').value.trim();
        location.hash = '#/' + (v ? '?q=' + encodeURIComponent(v) : '');
    };
    const d = list(await api.households({ q }));
    $('#tb').innerHTML = d.length
        ? `<table><thead><tr><th>Mã hộ</th><th>Chủ hộ</th><th>Căn hộ / Địa chỉ</th><th class="r">Diện tích (m²)</th><th>SĐT</th></tr></thead><tbody>${d
              .map(
                  (h) =>
                      `<tr><td><a href="${hh(h.code)}">${esc(h.code)}</a></td><td>${esc(h.head_name)}</td><td>${esc(h.address)}</td><td class="r">${num(h.area_m2)}</td><td>${esc(h.phone)}</td></tr>`
              )
              .join('')}</tbody></table>`
        : '<p class="empty">Không có hộ khẩu nào</p>';
}

function vNew() {
    app.innerHTML =
        head('Thêm hộ khẩu') +
        `<form id="fm" class="card grid">${form(HF)}${actions('#/')}</form>`;
    bind($('#fm'), async () => {
        const b = collect($('#fm'), HF);
        await api.createHousehold(b);
        toast('Đã tạo hộ khẩu');
        location.hash = hh(b.code);
    });
}

async function vDetail(c) {
    const [h, rs] = await Promise.all([
        api.household(c),
        canEdit ? api.residents(c).catch(() => null) : Promise.resolve(null)
    ]);
    const rl = rs ? list(rs) : null;
    const acts = canEdit
        ? `<a class="btn" href="${hh(c)}/edit">Sửa</a><a class="btn ghost" href="${hh(c)}/history">Lịch sử</a>`
        : '';
    let res = '';
    if (canEdit) {
        res = `<div class="top"><h3>Nhân khẩu</h3><div class="acts"><a class="btn sm" href="${hh(c)}/r/new">+ Thêm nhân khẩu</a><a class="btn sm ghost" href="${hh(c)}/birth">+ Khai sinh</a></div></div>`;
        res += rl
            ? rl.length
                ? `<table><thead><tr><th>Họ tên</th><th>Ngày sinh</th><th>Giới tính</th><th>Quan hệ</th><th>CCCD</th><th>Trạng thái</th><th></th></tr></thead><tbody>${rl
                      .map(
                          (r) =>
                              `<tr><td>${esc(r.full_name)}</td><td>${fd(r.dob)}</td><td>${esc(GEN[r.gender] || r.gender)}</td><td>${esc(r.relationship)}</td><td>${esc(r.id_number)}</td><td>${esc(r.status)}</td><td class="r"><a href="${hh(c)}/r/${encodeURIComponent(r.id)}/edit">Sửa</a> · <a href="${hh(c)}/r/${encodeURIComponent(r.id)}/events">Sự kiện</a></td></tr>`
                      )
                      .join('')}</tbody></table>`
                : '<p class="empty">Chưa có nhân khẩu</p>'
            : '<p class="empty err">Không tải được danh sách nhân khẩu</p>';
    }
    app.innerHTML =
        head('Hộ ' + h.code, '<a class="btn ghost" href="#/">← Danh sách</a>' + acts) +
        `<div class="card"><dl><dt>Mã hộ</dt><dd>${esc(h.code)}</dd><dt>Chủ hộ</dt><dd>${esc(h.head_name)}</dd><dt>Căn hộ / Địa chỉ</dt><dd>${esc(h.address)}</dd><dt>Diện tích</dt><dd>${num(h.area_m2)} m²</dd><dt>Số điện thoại</dt><dd>${esc(h.phone) || '—'}</dd></dl></div>` +
        (canEdit ? `<div class="card">${res}</div>` : '');
}

async function vEdit(c) {
    const h = await api.household(c);
    app.innerHTML =
        head('Sửa hộ ' + c) +
        `<form id="fm" class="card grid">${form(HF, h, ['code'])}${actions(hh(c))}</form>`;
    bind($('#fm'), async () => {
        const b = collect($('#fm'), HF);
        delete b.code;
        await api.updateHousehold(c, b);
        toast('Đã cập nhật hộ khẩu');
        location.hash = hh(c);
    });
}

async function vHist(c) {
    const d = list(await api.history(c));
    app.innerHTML =
        head('Lịch sử hộ ' + c, `<a class="btn ghost" href="${hh(c)}">← Quay lại</a>`) +
        `<div class="card">${
            d.length
                ? `<table><thead><tr><th>Thời gian</th><th>Người thực hiện</th><th>Trường</th><th>Giá trị cũ</th><th>Giá trị mới</th></tr></thead><tbody>${d
                      .map(
                          (e) =>
                              `<tr><td>${ft(e.changed_at)}</td><td>${esc(e.changed_by)}</td><td>${esc(e.field)}</td><td>${esc(e.old_value)}</td><td>${esc(e.new_value)}</td></tr>`
                      )
                      .join('')}</tbody></table>`
                : '<p class="empty">Chưa có thay đổi nào</p>'
        }</div>`;
}

function vResNew(c) {
    app.innerHTML =
        head('Thêm nhân khẩu — hộ ' + c) +
        `<form id="fm" class="card grid">${form(RF)}${actions(hh(c))}</form>`;
    bind($('#fm'), async () => {
        await api.addResident(c, collect($('#fm'), RF));
        toast('Đã thêm nhân khẩu');
        location.hash = hh(c);
    });
}

function vBirth(c) {
    app.innerHTML =
        head('Khai sinh — hộ ' + c) +
        `<form id="fm" class="card grid">${form(BF)}${actions(hh(c))}</form>`;
    bind($('#fm'), async () => {
        await api.birth(c, collect($('#fm'), BF));
        toast('Đã ghi nhận khai sinh');
        location.hash = hh(c);
    });
}

async function findRes(c, id) {
    const r = list(await api.residents(c)).find((x) => String(x.id) === String(id));
    if (!r) throw new ApiErr(404, 'Không tìm thấy nhân khẩu');
    return r;
}

async function vResEdit(c, id) {
    const r = await findRes(c, id);
    app.innerHTML =
        head('Sửa nhân khẩu — ' + r.full_name) +
        `<form id="fm" class="card grid">${form(RF, r)}${actions(hh(c))}</form>`;
    bind($('#fm'), async () => {
        await api.updateResident(id, collect($('#fm'), RF));
        toast('Đã cập nhật nhân khẩu');
        location.hash = hh(c);
    });
}

async function vEvents(c, id) {
    const [r, ev] = await Promise.all([findRes(c, id), api.events(id)]);
    const d = list(ev);
    app.innerHTML =
        head('Sự kiện — ' + r.full_name, `<a class="btn ghost" href="${hh(c)}">← Quay lại</a>`) +
        `<div class="card">${
            d.length
                ? `<table><thead><tr><th>Loại</th><th>Bắt đầu</th><th>Kết thúc</th><th>Ghi chú</th><th>Ghi nhận lúc</th></tr></thead><tbody>${d
                      .map(
                          (e) =>
                              `<tr><td>${esc(EV[e.type] || e.type)}</td><td>${fd(e.start_date)}</td><td>${fd(e.end_date)}</td><td>${esc(e.note)}</td><td>${ft(e.created_at)}</td></tr>`
                      )
                      .join('')}</tbody></table>`
                : '<p class="empty">Chưa có sự kiện nào</p>'
        }</div><h3>Ghi nhận sự kiện mới</h3><form id="fm" class="card grid">${form(EF)}<div class="acts full"><button class="btn" type="submit">Ghi nhận</button></div></form>`;
    const t = $('#f_type');
    const er = $('#row_end_date');
    const sync = () => er.classList.toggle('hide', !TEMP.includes(t.value));
    t.onchange = sync;
    sync();
    bind($('#fm'), async () => {
        await api.addEvent(id, collect($('#fm'), EF));
        toast('Đã ghi nhận sự kiện');
        route();
    });
}

const R = [
    [/^\/$/, vList],
    [/^\/new$/, vNew],
    [/^\/h\/([^/]+)$/, vDetail],
    [/^\/h\/([^/]+)\/edit$/, vEdit],
    [/^\/h\/([^/]+)\/history$/, vHist],
    [/^\/h\/([^/]+)\/r\/new$/, vResNew],
    [/^\/h\/([^/]+)\/birth$/, vBirth],
    [/^\/h\/([^/]+)\/r\/([^/]+)\/edit$/, vResEdit],
    [/^\/h\/([^/]+)\/r\/([^/]+)\/events$/, vEvents]
];

async function route() {
    const p = location.hash.slice(1).split('?')[0] || '/';
    if (!canEdit && !/^\/$|^\/h\/[^/]+$/.test(p)) {
        location.hash = '#/';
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
                head('Có lỗi xảy ra') +
                `<p class="err">${esc(e.message)}</p><a class="btn ghost" href="#/">Về danh sách</a>`;
        }
        return;
    }
    location.hash = '#/';
}

$('#role').textContent = role || '';
$('#role').hidden = !role;
$('#out').onclick = async () => {
    try {
        await api.logout();
    } catch (e) {}
    sessionStorage.clear();
    location.href = '/login.html';
};
window.addEventListener('hashchange', route);
route();
