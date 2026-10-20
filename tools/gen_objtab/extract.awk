# Copy C++ function definitions out of a fheroes2 source file, verbatim.
# Usage: awk -v sigs="sig1|sig2|..." -f extract.awk file.cpp
# Each signature is a literal substring of the function's first line; the function is copied
# from that line until its braces balance again.
BEGIN { n = split(sigs, want, "|"); depth = 0; copying = 0 }
{
    if (!copying) {
        for (i = 1; i <= n; i++)
            if (want[i] != "" && index($0, want[i]) > 0) { copying = 1; seen = 0; found[i] = 1; break }
    }
    if (copying) {
        print
        line = $0
        o = gsub(/\{/, "{", line); c = gsub(/\}/, "}", line)
        depth += o - c
        if (o > 0) seen = 1
        if (seen && depth == 0) { copying = 0; print "" }
    }
}
END { for (i = 1; i <= n; i++) if (!found[i]) { print "extract.awk: not found: " want[i] > "/dev/stderr"; bad = 1 } exit bad }
