const API = '/api';
const MSG = {
    400: 'Dữ liệu không hợp lệ',
    403: 'Bạn không có quyền thực hiện thao tác này',
    404: 'Không tìm thấy dữ liệu',
    409: 'Dữ liệu trùng hoặc xung đột',
    423: 'Tài khoản đang bị khóa',
    500: 'Lỗi hệ thống'
};

class ApiErr extends Error {
    constructor(status, message, data = null) {
        super(message);
        this.status = status;
        this.data = data;
    }
}

const qs = (o) => {
    const p = new URLSearchParams();
    Object.entries(o || {}).forEach(([k, v]) => {
        if (v !== '' && v != null) p.set(k, v);
    });
    const s = p.toString();
    return s ? '?' + s : '';
};

async function req(method, path, body) {
    let r;
    try {
        r = await fetch(API + path, {
            method,
            credentials: 'same-origin',
            headers: body ? { 'Content-Type': 'application/json' } : {},
            body: body ? JSON.stringify(body) : undefined
        });
    } catch (e) {
        throw new ApiErr(0, 'Không kết nối được máy chủ');
    }
    let d = null;
    try {
        d = await r.json();
    } catch (e) {}
    if (r.status === 401) {
        sessionStorage.clear();
        location.href = '/login.html';
        throw new ApiErr(401, 'Phiên đăng nhập đã hết hạn');
    }
    if (!r.ok) {
        const m = d && (d.message || d.error);
        throw new ApiErr(r.status, typeof m === 'string' ? m : MSG[r.status] || 'Có lỗi xảy ra', d?.data);
    }
    return d?.data ?? d;
}

const enc = encodeURIComponent;

const api = {
    me: () => req('GET', '/auth/me'),
    logout: () => req('POST', '/auth/logout'),
    households: (q) => req('GET', '/households' + qs(q)),
    createHousehold: (b) => req('POST', '/households', b),
    household: (c) => req('GET', '/households/' + enc(c)),
    updateHousehold: (c, b) => req('PUT', '/households/' + enc(c), b),
    moveOut: (c, b) => req('POST', '/households/' + enc(c) + '/move-out', b),
    split: (c, b) => req('POST', '/households/' + enc(c) + '/split', b),
    history: (c) => req('GET', '/households/' + enc(c) + '/history'),
    residents: (c, archived = false) => req('GET', '/households/' + enc(c) + '/residents' + (archived ? '?include_inactive=1' : '')),
    payments: (c) => req('GET', '/households/' + enc(c) + '/payments'),
    addResident: (c, b) => req('POST', '/households/' + enc(c) + '/residents', b),
    updateResident: (id, b) => req('PUT', '/residents/' + enc(id), b),
    events: (id) => req('GET', '/residents/' + enc(id) + '/events'),
    addEvent: (id, b) => req('POST', '/residents/' + enc(id) + '/events', b),
    birth: (c, b) => req('POST', '/households/' + enc(c) + '/births', b)
};
