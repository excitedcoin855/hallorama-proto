// Thin offline-safe API wrapper for Hallorama Studio v3 (127.0.0.1 only).

export async function apiFetch(url, options = {}) {
  const init = { ...options };
  if (init.body && typeof init.body === "object" && !(init.body instanceof FormData)) {
    init.headers = { "Content-Type": "application/json", ...(init.headers || {}) };
    init.body = JSON.stringify(init.body);
  }
  const res = await fetch(url, init);
  const text = await res.text();
  let data = null;
  try {
    data = text ? JSON.parse(text) : null;
  } catch {
    data = { raw: text };
  }
  if (!res.ok) {
    const err = new Error(data?.detail?.message || data?.detail || `${res.status} ${res.statusText}`);
    err.status = res.status;
    err.payload = data;
    throw err;
  }
  return data;
}

export const api = {
  get: (url) => apiFetch(url),
  post: (url, body) => apiFetch(url, { method: "POST", body }),
  put: (url, body) => apiFetch(url, { method: "PUT", body }),
  del: (url) => apiFetch(url, { method: "DELETE" }),
};
