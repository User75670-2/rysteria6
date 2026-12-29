const fs = require("fs");
const http = require("http");
const net = require("net");
const path = require("path");

const publicDir = path.join(__dirname, "Client", "public");
const listenPort = Number(process.env.TUNNEL_PROXY_PORT || 8080);

const contentTypes = {
  ".css": "text/css; charset=utf-8",
  ".html": "text/html; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".png": "image/png",
  ".svg": "image/svg+xml",
  ".wasm": "application/wasm",
};

function serveStatic(req, res) {
  let pathname;
  try {
    pathname = decodeURIComponent(new URL(req.url, "http://localhost").pathname);
  } catch {
    res.writeHead(400).end("Bad request");
    return;
  }

  const relativePath = pathname === "/" ? "index.html" : pathname.slice(1);
  const filePath = path.resolve(publicDir, relativePath);
  if (filePath !== publicDir && !filePath.startsWith(publicDir + path.sep)) {
    res.writeHead(403).end("Forbidden");
    return;
  }

  fs.stat(filePath, (error, stats) => {
    if (error || !stats.isFile()) {
      res.writeHead(404).end("Not found");
      return;
    }

    res.writeHead(200, {
      "Cache-Control": "no-cache",
      "Content-Type": contentTypes[path.extname(filePath)] || "application/octet-stream",
    });
    fs.createReadStream(filePath).pipe(res);
  });
}

function proxyApi(req, res) {
  const headers = { ...req.headers, "X-Forwarded-For": req.socket.remoteAddress || "" };
  const upstream = http.request(
    {
      hostname: "127.0.0.1",
      port: 55554,
      path: req.url,
      method: req.method,
      headers,
    },
    (upstreamResponse) => {
      res.writeHead(upstreamResponse.statusCode || 502, upstreamResponse.headers);
      upstreamResponse.pipe(res);
    }
  );

  upstream.on("error", (error) => {
    res.writeHead(502, { "Content-Type": "text/plain; charset=utf-8" });
    res.end(`API proxy error: ${error.message}`);
  });
  req.pipe(upstream);
}

const server = http.createServer((req, res) => {
  if (req.url === "/api" || req.url.startsWith("/api/")) {
    proxyApi(req, res);
  } else {
    serveStatic(req, res);
  }
});

server.on("upgrade", (req, socket, head) => {
  const upstream = net.connect(1234, "127.0.0.1", () => {
    let requestHeaders = [];
    for (let i = 0; i < req.rawHeaders.length; i += 2) {
      const name = req.rawHeaders[i];
      if (name.toLowerCase() === "host") continue;
      if (name.toLowerCase() === "x-forwarded-for") continue;
      requestHeaders.push(`${name}: ${req.rawHeaders[i + 1]}`);
    }

    const forwardedFor = req.headers["x-forwarded-for"];
    const clientAddress = forwardedFor
      ? String(forwardedFor).split(",")[0].trim()
      : req.socket.remoteAddress || "";
    requestHeaders.push(`Host: 127.0.0.1:1234`);
    requestHeaders.push(`X-Forwarded-For: ${clientAddress}`);

    upstream.write(
      `${req.method} ${req.url} HTTP/${req.httpVersion}\r\n` +
        requestHeaders.join("\r\n") +
        "\r\n\r\n"
    );
    if (head.length) upstream.write(head);
  });

  upstream.on("error", (error) => socket.destroy(error));
  socket.on("error", () => upstream.destroy());
  upstream.pipe(socket);
  socket.pipe(upstream);
});

server.listen(listenPort, "0.0.0.0", () => {
  console.log(`Tunnel proxy listening on http://0.0.0.0:${listenPort}`);
});
