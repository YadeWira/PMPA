{ StartThread: a bare thread (BeginThread) with the vendored PJA's
  out-of-memory reserve (pjareserve): none is created without room for it,
  since FreePascal ends the process when a thread has no memory for its
  threadvars. The libraries install the reserve (InstallReserve); in the
  pmpa command, which does not, this is BeginThread. }
unit pmpareserve;

{$I pmpa.inc}
{$ifopt R-}{$fatal pmpareserve: range checks ($R+) are mandatory}{$endif}
{$ifopt Q-}{$fatal pmpareserve: overflow checks ($Q+) are mandatory}{$endif}

interface

{ 0 when there is no memory for a thread: then there is none to wait for }
function StartThread(fn: TThreadFunc; p: Pointer): TThreadID;

implementation

uses pjareserve;

function StartThread(fn: TThreadFunc; p: Pointer): TThreadID;
var room: Pointer; id: TThreadID;
begin
  if not HoldRoom(room) then Exit(TThreadID(0));
  id := TThreadID(0);
{$ifdef windows}
  { suspended until its room is given back, as TThread's }
  OurThread(True);
  Result := BeginThread(nil, DefaultStackSize, fn, p, 4 { CREATE_SUSPENDED }, id);
  OurThread(False);
  ThreadStarting(room);
  if Result = TThreadID(0) then Exit;
  ResumeThread(Result);
  ThreadStarted;
{$else}
  Result := BeginThread(fn, p, id);
  if Result <> TThreadID(0) then ThreadBegun;
{$endif}
end;

end.
