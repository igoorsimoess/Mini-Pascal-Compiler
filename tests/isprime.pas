program isprime;
{ Prime number check.
  Reads one integer N from the command line and prints "true" or "false"
  indicating whether N is prime.
  Example:  ./isprime 17  ->  true }
var
  n : integer;

function prime(x : integer) : boolean;
var
  i : integer;
  result : boolean;
begin
  if x < 2 then
    result := false
  else
  begin
    result := true;
    i := 2;
    while (i * i) <= x do
    begin
      if (x mod i) = 0 then
        result := false;
      i := i + 1
    end
  end;
  prime := result
end;

begin
  n := readarg(1);
  writeln(prime(n))
end.
