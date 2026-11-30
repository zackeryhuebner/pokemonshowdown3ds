# Stand-in for play.pokemonshowdown.com/api/ : password login sets a session cookie, upkeep accepts it.
import http.server, json, urllib.parse
SESSIONS = {}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0))
        q = {k: v[0] for k, v in urllib.parse.parse_qs(self.rfile.read(n).decode()).items()}
        act = self.path.split('/api/')[-1]
        headers, body = [], {}
        if act == 'login':
            if q.get('pass') == 'hunter2':
                sid = f"{q['name']},{len(SESSIONS) + 1},secret{len(SESSIONS) + 1}"
                SESSIONS[sid] = q['name']
                headers.append(('Set-Cookie', 'sid=' + urllib.parse.quote(sid, safe='') + '; Max-Age=31363200; Path=/; Secure'))
                body = {'actionsuccess': True, 'assertion': 'ok', 'curuser': {'loggedin': True, 'username': q['name']}}
            else:
                body = {'actionsuccess': False, 'assertion': False}
        elif act == 'upkeep':
            name = SESSIONS.get(q.get('sid', ''))
            body = {'loggedin': bool(name), 'username': name or '', 'assertion': 'ok' if name else ''}
        elif act == 'logout':
            ok = SESSIONS.pop(q.get('sid', ''), None) is not None
            body = {'actionsuccess': ok}
        data = (']' + json.dumps(body)).encode()
        self.send_response(200)
        for k, v in headers: self.send_header(k, v)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)
http.server.HTTPServer(('127.0.0.1', 8001), H).serve_forever()
