"""A local stand-in for Turing (turing.jaybulb.com) that the QEMU guest reaches over its own HTTPS, so a check needs
neither the internet nor the Mac relay (v16).

serve(tmp, Handler) makes a throwaway CA and a certificate for 10.0.2.2 in tmp, serves Handler (an
http.server.BaseHTTPRequestHandler: the check's own answers) over TLS on a free port, and returns (port, ca). Build the
kernel with TLS_TA=<ca> and SAM_HOSTED_HOST=10.0.2.2, SAM_HOSTED_PORT=<port>; the guest's 10.0.2.2 is this host.
"""
import http.server, ssl, subprocess, threading

def serve(tmp, handler):
    def sh(*a): subprocess.run(a, cwd=tmp, check=True, capture_output=True)
    sh("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "365", "-subj", "/CN=turing stub CA",
       "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-keyout", "ca.key", "-out", "ca.pem")
    open(tmp + "/server.ext", "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\n"
                                         "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2,IP:10.0.2.2\n")
    sh("openssl", "req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", "s.key", "-out", "s.csr")
    sh("openssl", "x509", "-req", "-in", "s.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-days", "30",
       "-sha256", "-extfile", "server.ext", "-out", "s.pem")
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(tmp + "/s.pem", tmp + "/s.key")
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv.server_address[1], tmp + "/ca.pem"
