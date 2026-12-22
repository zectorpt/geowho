#!/usr/bin/env python3
"""Fake geolocation API. Prints its port; logs each request path to argv[1]."""
import http.server, json, sys

class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        with open(sys.argv[1], "a") as f:
            f.write(self.path + "\n")
        kind, ip = self.path.split("?")[0].strip("/").split("/")
        code, body = 200, {}
        if kind == "limit":
            code = 429
        elif kind == "auth" and self.headers.get("Authorization") != "Bearer s3cr&t":
            code = 401
        else:
            body = {"ok": True, "geo": [{"cc": "PT", "city": "Oei\x1b[31mras"}],
                    "net": {"isp": "Test ISP", "asn": 64500}, "ip": ip}
        self.send_response(code)
        self.end_headers()
        self.wfile.write(json.dumps(body).encode())
    def log_message(self, *a):
        pass

s = http.server.HTTPServer(("127.0.0.1", 0), H)
print(s.server_port, flush=True)
s.serve_forever()
