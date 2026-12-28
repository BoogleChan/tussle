# keeps what MOCKUP.measure() gives: python save.py, then POST the table to it once (127.0.0.1 only); it writes frames.js and stops
import http.server
class H(http.server.BaseHTTPRequestHandler):
    def do_OPTIONS(s): s.send_response(204); s.send_header("Access-Control-Allow-Origin","*"); s.end_headers()
    def do_POST(s):
        t=s.rfile.read(int(s.headers["Content-Length"])).decode()
        open("frames.js","w",newline="\n").write("// each fighter's middle (x, y) and the height it is seen at, idle and in each pose: MOCKUP.measure(), from the models\nconst FRAMES="+t.replace('},"','},\n"')+";\n")
        s.send_response(200); s.send_header("Access-Control-Allow-Origin","*"); s.end_headers()
http.server.HTTPServer(("127.0.0.1",8399),H).handle_request()
