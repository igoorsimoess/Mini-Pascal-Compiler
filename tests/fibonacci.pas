program fibonacci;
{ Fibonacci number.
  Reads an integer N from the command line and prints the N-th Fibonacci
  number (0-indexed: fib(0)=0, fib(1)=1, fib(2)=1, ...).
  Example:  ./fibonacci 10  ->  55 }
var
  n : integer;

function fib(k : integer) : integer;
var
  a, b, t, i : integer;
begin
  a := 0;
  b := 1;
  for i := 1 to k do
  begin
    t := a + b;
    a := b;
    b := t
  end;
  fib := a
end;

begin
  n := readarg(1);
  writeln(fib(n))
end.
