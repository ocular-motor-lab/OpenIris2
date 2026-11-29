// JSON-RPC 2.0 over a WebSocket: one message per text frame (the engine's TCP form without the
// newline). Replies resolve the promise of their id; notifications go to the handlers.
export class Rpc {
  constructor(url) {
    this.url = url; this.next = 1; this.pending = new Map(); this.handlers = new Map();
    this.onclose = () => {}; this.onopen = () => {};
  }
  on(method, fn) { this.handlers.set(method, fn); }
  connect() {
    return new Promise((resolve, reject) => {
      const ws = this.ws = new WebSocket(this.url);
      ws.onopen = () => { this.onopen(); resolve(); };
      ws.onerror = () => reject(new Error("can't reach the bridge"));
      ws.onclose = (e) => {
        for (const p of this.pending.values()) p.reject(new Error(e.reason || "disconnected"));
        this.pending.clear(); this.onclose(e.reason);
      };
      ws.onmessage = (e) => {
        const m = JSON.parse(e.data);
        if (m.id !== undefined && this.pending.has(m.id)) {
          const p = this.pending.get(m.id); this.pending.delete(m.id);
          if (m.error) p.reject(new Error(m.error.message)); else p.resolve(m.result);
        } else if (m.method && this.handlers.has(m.method)) this.handlers.get(m.method)(m.params);
      };
    });
  }
  call(method, params = {}) {
    return new Promise((resolve, reject) => {
      const id = this.next++;
      this.pending.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ jsonrpc: "2.0", id, method, params }));
    });
  }
}
