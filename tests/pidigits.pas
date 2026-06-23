program pidigits;
{ Pi digits via Machin's formula in fixed-point integer arithmetic:

      pi = 16 * arctan(1/5) - 4 * arctan(1/239)

  arctan(1/x) is summed as the Taylor series 1/x - 1/(3 x^3) + 1/(5 x^5) - ...
  scaled by a fixed factor SCALE so it can be done with integers only. The
  series for each term is divided by x*x every step, so it terminates as soon
  as the scaled term underflows to zero.

  Reads an integer N from the command line and prints the first N digits of
  pi (the leading "3" counts as the first digit), e.g.

      ./pidigits 10  ->  3.141592653

  SCALE = 10^17 keeps every intermediate value inside a signed 64-bit integer,
  so results are exact for roughly the first 15 digits. }

var
  n, count, scale, pirval, ipart, frac : integer;

{ Returns SCALE * arctan(1/x), computed with integer arithmetic. }
function arctan(x : integer; s : integer) : integer;
var
  sum, power, term, k, xsq : integer;
begin
  xsq   := x * x;
  power := s div x;        { s / x^1 }
  sum   := 0;
  k     := 0;
  while power > 0 do
  begin
    term := power div (2 * k + 1);
    if (k mod 2) = 0 then
      sum := sum + term
    else
      sum := sum - term;
    power := power div xsq;
    k     := k + 1
  end;
  arctan := sum
end;

begin
  n := readarg(1);

  scale  := 100000000000000000;          { 10^17 }
  pirval := 16 * arctan(5, scale) - 4 * arctan(239, scale);

  { Integer part then fractional digits. }
  ipart := pirval div scale;
  frac  := pirval mod scale;

  write(ipart);
  write('.');

  count := 1;                            { the "3" already counts as digit 1 }
  while count < n do
  begin
    frac := frac * 10;
    write(frac div scale);
    frac := frac mod scale;
    count := count + 1
  end;

  writeln('')
end.
