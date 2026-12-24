# Multi-Threaded Web Crawler

A high-throughput web crawler written in C++ on raw Winsock. No libcurl, no HTTP
library, no async framework — just BSD sockets, `select()`, and Win32 threads.
It reads a seed file of up to a million URLs, fans them out across a configurable
pool of worker threads, and pushes the pipeline as hard as the network and DNS
will allow while printing live throughput stats.

Built as a systems exercise in network programming: the interesting parts are the
hand-rolled HTTP client, the bounded-memory receive loop, and keeping thousands
of threads contending on shared state without falling over.

## What it does

Each URL that comes off the queue passes through a funnel of filters, cheapest
first, so expensive work is only spent on URLs that survive:

seed file → queue → URL parse → host uniqueness → DNS → IP uniqueness
          → robots.txt check → page GET → HTML link extraction

1. **URL parsing** — splits scheme, host, port, and request path by hand.
   Strips fragments, validates the port range, rejects oversized hosts and
   request strings, defaults to port 80.
2. **Host uniqueness** — a shared `set<string>` drops any host already seen, so
   a million URLs pointing at a few hundred thousand sites only cost a few
   hundred thousand DNS lookups.
3. **DNS** — numeric IPs short-circuit the resolver; everything else goes through
   `gethostbyname()`.
4. **IP uniqueness** — a shared `set<DWORD>` catches the case where many distinct
   hostnames resolve to the same server (shared hosting, CDN parking pages).
5. **robots.txt** — a `HEAD /robots.txt` request; the host is only crawled if the
   server has no robots file to honor.
6. **Page download** — `GET` the actual path, require a 2xx, cap the body at 2 MB.
7. **Link extraction** — the HTML body is handed to a parser that resolves and
   counts outbound links.

Failures at any stage are silent and cheap: the worker drops the URL and pulls
the next one.

## Design notes

**The receive loop.** `Socket::Read()` is the core of the HTTP client. It runs a
`select()`-gated `recv()` loop against a single deadline — 10 seconds for the
*entire* download, not per-read, recomputed on every iteration so a slow-drip
server can't hold a thread hostage indefinitely. The buffer starts at 4 KB and
doubles whenever free space drops below a 1 KB threshold, with a hard byte cap
passed in per request (16 KB for robots, 2 MB for pages). Between requests the
buffer is reused; if a previous page grew it past 32 KB it's released and
reallocated small, so one huge page doesn't permanently inflate a thread's
footprint. Responses are rejected up front unless they begin with `HTTP/`.

**Concurrency.** A fixed pool of worker threads share one queue and two
uniqueness sets, each behind its own `CRITICAL_SECTION` — three separate locks
rather than one, so a DNS-bound thread inserting an IP doesn't block a thread
dequeuing a URL. All statistics counters are updated with `InterlockedIncrement`
/ `InterlockedAdd64` and never touched under a lock. Each worker owns its own
`Socket` and HTML parser instance, so the hot path allocates nothing shared.

**Seed file loading.** The input file is read once into a single buffer with
`ReadFile`, then tokenized in place: line terminators are overwritten with `\0`
and the queue holds pointers into that one allocation. A million URLs cost one
64 MB read and zero per-URL allocations. It handles any mix of `\r`, `\n`, and
blank lines.

**Live stats.** A dedicated thread wakes every 2 seconds on a `WaitForSingleObject`
against a quit event and prints the funnel at each stage, plus pages/second and
Mbps computed from deltas since the last tick:

[ 30]  500 Q 894525 E  105479 H  15794 D   2873 I  2000 R   299 C   116 L    6K
      *** crawling 3.0 pps @ 0.5 Mbps

`Q` queue depth, `E` extracted, `H` passed host uniqueness, `D` DNS resolved,
`I` passed IP uniqueness, `R` passed robots, `C` crawled, `L` links found.
Watching those columns diverge is how you find the bottleneck — a wide `H`→`D`
gap means DNS is the wall, a wide `R`→`C` gap means the network is.

On exit it prints totals, aggregate rates, bytes downloaded, and an HTTP status
code histogram.

## Building

Visual Studio 2022, x64 (the bundled HTML parser library is 64-bit only — 32-bit
builds fail at compile time by design). Open `crawler.sln` and build, or:

msbuild crawler.sln /p:Configuration=Release /p:Platform=x64

Release builds matter here; the debug parser library is dramatically slower.

## Usage

crawler.exe <thread-count> <URL-input.txt>

crawler.exe 500 URL-input-1M.txt

One URL per line. Thread counts in the hundreds to low thousands are where this
gets interesting — the pipeline is DNS- and latency-bound, not CPU-bound, so
throughput keeps climbing well past core count.

## Results

Against a 1M-URL seed list with 3500 threads, on a residential connection:

| Metric | Value |
|---|---|
| URLs extracted | 1,000,004 @ ~3,000/s |
| DNS lookups | 26,936 |
| Pages crawled | 1,055 (35 MB) |
| Links parsed | 50,783 |

The steep drop-off from a million URLs to a thousand crawled pages is the point,
not a bug: this seed list is from 2015 and most of those hosts no longer resolve.
The uniqueness filters and robots check discard the rest before any bandwidth is
spent on them.

## Roadmap

- **HTTPS support** (in progress) — TLS via Schannel or OpenSSL, port 443,
  scheme-aware parsing, and certificate validation, so the crawler isn't limited
  to the shrinking plaintext web.
- Real robots.txt parsing (`Disallow` rules and `Crawl-delay`) instead of a
  presence check.
- Asynchronous DNS, to stop burning a thread per blocking `gethostbyname()`.
- Recursive crawling: feed extracted links back into the frontier instead of
  only counting them.
- HTTP/1.1 with keep-alive and chunked transfer decoding.

## Known limitations

Windows-only by design — it leans on Win32 threads, critical sections, and
Winsock throughout. The uniqueness sets grow without bound, which is fine for a
single bounded run but not for a long-lived crawl. Only `http://` on the
plaintext path is handled today, and redirects are counted but not followed.
