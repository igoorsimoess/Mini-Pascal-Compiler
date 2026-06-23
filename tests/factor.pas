program factor;
{ Integer factorization.
  Reads one integer N from the command line and prints its prime factors.
  Example:  ./factor 84  ->  2 2 3 7 }
var
  n, d : integer;

begin
  n := readarg(1);

  if n < 2 then
    writeln(n)
  else
  begin
    d := 2;
    while n > 1 do
    begin
      while (n mod d) = 0 do
      begin
        write(d);
        write(' ');
        n := n div d
      end;
      d := d + 1
    end;
    writeln('')
  end
end.
