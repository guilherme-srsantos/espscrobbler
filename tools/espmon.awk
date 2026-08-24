# espmon line filter: normalize ESP32 UART output for the shared log.
#
#  - strips trailing CR (firmware emits CRLF; a raw log shows ^M)
#  - drops lines dominated by binary noise: esptool sync packets and
#    baud-mismatch bytes captured while the port switches speeds during
#    reset/flash (e.g. "Calcue^@^XM-UM-5M-A data check failed")
#
# Run with LC_ALL=C so character comparisons are byte-wise.

{
  s = $0
  cr = index(s, "\r")
  if (cr) s = substr(s, 1, cr - 1)
  n = length(s)
  bad = 0
  for (i = 1; i <= n; i++) {
    c = substr(s, i, 1)
    if (c == "\t") continue
    if (c < " " || c > "~") bad++
  }
  if (n > 0 && bad * 5 > n) next
  printf "%s %s\n", strftime("%H:%M:%S"), s
  fflush()
}
