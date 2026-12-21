{ pmpa1's stream (zpaq-std's codec, doc/ZPAQSTD.md): every file through it
  and back.

    test_pmpa1 [-seg <dir>] <file> ...

  -seg: also writes, for each file, what zpaq-std puts in a segment (the
  size, u32, and the stream) as <dir>/<name>.seg, for the ZPAQL decoder's
  test. }
program test_pmpa1;
{$mode objfpc}{$H+}
uses {$ifdef unix}cthreads,{$endif} SysUtils, Classes, pmpac, pmpacodec;

function Load(const fn: string): TBytes;
var f: TFileStream;
begin
  Result := nil;
  f := TFileStream.Create(fn, fmOpenRead or fmShareDenyNone);
  try
    SetLength(Result, f.Size);
    if f.Size > 0 then f.ReadBuffer(Result[0], f.Size);
  finally f.Free; end;
end;

var
  i, fails, taken, k: Integer; dir: string; d, s, t, u, b: TBytes; f: TFileStream; n: LongWord;
  a, z: Int64;
begin
  fails := 0; taken := 0; a := 0; z := 0; dir := '';
  i := 1;
  if ParamStr(1) = '-seg' then begin dir := ParamStr(2); i := 3; end;
  for i := i to ParamCount do
  begin
    d := Load(ParamStr(i));
    if (Length(d) = 0) or (Pmpa1Takes(@d[0], Length(d)) <> 1) or not Pmpa1Encode(d, s) then begin WriteLn(ExtractFileName(ParamStr(i)), ': not taken'); Continue; end;
    Inc(taken); Inc(a, Length(d)); Inc(z, Length(s));
    if not Pmpa1Decode(s, Length(d), b) or (Length(b) <> Length(d)) or not CompareMem(@b[0], @d[0], Length(d)) then
    begin
      Inc(fails); WriteLn('FAIL: ', ParamStr(i), ' does not come back');
    end;
    { as zpaq-std gives it: its list of fragments after the file }
    t := Copy(d); SetLength(t, Length(d) + 24);
    for k := 0 to 23 do t[Length(d) + k] := (k * 37) and 255;
    if not Pmpa1Encode(t, u) or not Pmpa1Decode(u, Length(t), b) or (Length(b) <> Length(t))
       or not CompareMem(@b[0], @t[0], Length(t)) then
    begin
      Inc(fails); WriteLn('FAIL: ', ParamStr(i), ' and a list of fragments do not come back');
    end;
    { a damaged stream: an answer, never a crash }
    for k := 1 to 3 do
    begin
      b := Copy(s); b[1 + (Length(b) - 1) * k div 4] := b[1 + (Length(b) - 1) * k div 4] xor $55;
      Pmpa1Decode(b, Length(d), b);
    end;
    if dir <> '' then
    begin
      n := NtoLE(LongWord(Length(d)));
      f := TFileStream.Create(IncludeTrailingPathDelimiter(dir) + ChangeFileExt(ExtractFileName(ParamStr(i)), '.seg'), fmCreate);
      try f.WriteBuffer(n, 4); f.WriteBuffer(s[0], Length(s)); finally f.Free; end;
    end;
  end;
  WriteLn(taken, ' files taken, ', a, ' -> ', z, ' bytes, ', fails, ' failures');
  if (fails > 0) or (taken = 0) then Halt(1);
end.
