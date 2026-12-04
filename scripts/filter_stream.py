import os
import sys
import argparse

# Filters a real Nasdaq ITCH 5.0 day file down to what this order book can replay:
# a raw day names ~8,900 symbols (OrderBook holds 8) and ~46% of its messages are
# types this project does not implement.
#
#   gunzip -c 12302019.NASDAQ_ITCH50.gz | python3 scripts/filter_stream.py     # -> data/real_stream.bin

SUPPORTED       = set(b'SRAFECXDU')     # the 9 types OrderBook::apply() handles
ORDER_TYPES     = set(b'AFECXDU')       # carry a meaningful stock_locate
MAX_LOCATES     = 8                     # array<SymbolBook,8>
DEFAULT_SYMBOLS = ['AAPL', 'MSFT', 'NVDA', 'AMD', 'INTC', 'MU', 'QCOM', 'AVGO']
DEFAULT_OUTPUT  = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'real_stream.bin'))

USAGE = 'filter a Nasdaq ITCH 5.0 stream down to a few symbols and the 9 supported types'

# Stream readers.
# ----------------------------------------------------------------
def read_exactly(stream, n : int) -> bytes:
    # a pipe can return short reads, so loop until n bytes or EOF.

    chunks    = []
    remaining = n

    while remaining:

        chunk = stream.read(remaining)

        if not chunk:
            break

        chunks.append(chunk)
        remaining -= len(chunk)

    return b''.join(chunks)

def blocks(stream):
    # yield each message body; stop on clean EOF or truncation.

    while True:

        prefix = read_exactly(stream, 2)

        if len(prefix) == 0:
            return

        if len(prefix) != 2:
            sys.stderr.write('warning: truncated length prefix at EOF\n')
            return

        length = int.from_bytes(prefix, 'big')
        body   = read_exactly(stream, length)

        if len(body) != length:
            sys.stderr.write('warning: truncated message body at EOF\n')
            return

        yield body

def ticker_of(body : bytes) -> str:
    # Stock field of an R message: 8 ASCII bytes at offset 11, space-padded.

    return body[11:19].decode('ascii', 'replace').rstrip()
# ----------------------------------------------------------------

# Counters.
# ----------------------------------------------------------------
def bump(counts : dict, key) -> None:

    counts[key] = counts.get(key, 0) + 1

def report(read_n : int, kept : dict, dropped : dict, selected : dict, wanted : list, bytes_out : int) -> None:

    emitted = sum(kept.values())

    sys.stderr.write('\nread     %d messages\n' % read_n)
    sys.stderr.write('emitted  %d messages, %d bytes\n' % (emitted, bytes_out))

    if read_n:
        sys.stderr.write('kept     %.3f%% of the input\n' % (100.0 * emitted / read_n))

    sys.stderr.write('\nby type kept:\n')
    for t in sorted(kept, key=lambda k: -kept[k]):
        sys.stderr.write('  %s: %d\n' % (t, kept[t]))

    sys.stderr.write('\ndropped:\n')
    for reason in sorted(dropped, key=lambda k: -dropped[k]):
        sys.stderr.write('  %-20s %d\n' % (reason, dropped[reason]))

    sys.stderr.write('\nsymbols found (%d of %d requested):\n' % (len(selected), len(wanted)))
    for locate in sorted(selected):
        sys.stderr.write('  locate %5d -> %s\n' % (locate, selected[locate]))

    missing = set(wanted) - set(selected.values())

    if missing:
        sys.stderr.write('  not in this file: %s\n' % ', '.join(sorted(missing)))
# ----------------------------------------------------------------

def filter_stream(src, out, wanted : list, max_messages : int = 0) -> None:

    wanted_set = set(wanted)

    selected  = {}   # stock_locate -> ticker, for the chosen symbols
    kept      = {}   # type character -> count emitted
    dropped   = {}   # reason -> count
    read_n    = 0
    bytes_out = 0

    for body in blocks(src):

        read_n += 1
        msg_type = body[0]

        if msg_type not in SUPPORTED:
            bump(dropped, 'unsupported type')
            continue

        locate = int.from_bytes(body[1:3], 'big')

        if msg_type == ord('R'):

            name = ticker_of(body)

            if name not in wanted_set:
                bump(dropped, 'other symbol')
                continue

            if locate in selected:
                bump(dropped, 'duplicate directory')
                continue

            selected[locate] = name

        elif msg_type in ORDER_TYPES:

            if locate not in selected:
                bump(dropped, 'other symbol')
                continue

        # S carries no symbol; it is a session marker and passes through.

        out.write(len(body).to_bytes(2, 'big'))
        out.write(body)

        bytes_out += 2 + len(body)
        bump(kept, chr(msg_type))

        if max_messages and sum(kept.values()) >= max_messages:
            sys.stderr.write('stopping: --max-messages reached\n')
            break

    out.flush()
    report(read_n, kept, dropped, selected, wanted, bytes_out)

if __name__ == "__main__":

    parser = argparse.ArgumentParser(description=USAGE)

    parser.add_argument("path", nargs="?", help="input file; omit to read stdin")

    parser.add_argument("--symbols", default=",".join(DEFAULT_SYMBOLS),
                        help="comma-separated tickers to keep (max %d)" % MAX_LOCATES)
    
    parser.add_argument("--max-messages", type=int, default=0,
                        help="stop after emitting this many messages (0 = no limit)")

    parser.add_argument("-o", "--output", default=DEFAULT_OUTPUT,
                        help="output file (default: data/real_stream.bin); '-' for stdout")
    
    args = parser.parse_args()

    wanted = [s.strip().upper() for s in args.symbols.split(",") if s.strip()]

    if len(wanted) > MAX_LOCATES:
        sys.stderr.write("error: %d symbols requested, OrderBook holds %d\n" % (len(wanted), MAX_LOCATES))
        sys.exit(1)

    src = open(args.path, "rb") if args.path else sys.stdin.buffer

    if args.output == "-":
        out = sys.stdout.buffer
    else:
        os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
        out = open(args.output, "wb")

    filter_stream(src, out, wanted, args.max_messages)

    if out is not sys.stdout.buffer:
        out.close()
        sys.stderr.write("wrote %s\n" % args.output)

    if args.path:
        src.close()
