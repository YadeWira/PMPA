{ libpmpa: PMPA as a shared library with a C interface (pmpa.h), for
  archivers and other programs. From PPA's libppa (pas/lib/ppalib.pas),
  itself shaped as PJA's libpja.

    pas/lib/build.sh <out dir>   -> pmpa.so / pmpa.dll / pmpa.dylib

  Built with the C part (pas/build_c.sh, position-independent), the filter
  (pmpafilter.c) and the 7-Zip codec plugin (pmpa7z.c). pmpa_compress and
  pmpa_decompress are pmpapack's Pack and Unpack (a .pmpa); the filter is
  C, and calls back here for memory and for the codec on each run of frames
  it finds (pmpacodec's EncodeFile and DecodeFile, the bare stream). The
  same file is a 7-Zip / 7-Zip-zstd plugin: the functions 7-Zip looks for
  (GetNumberOfMethods, GetMethodProperty, CreateDecoder, CreateEncoder,
  CreateObject, GetModuleProp) are pmpa7z.c's, exported from here.

  No exception leaves the library: every export catches them and returns
  an error code. The settings the command takes from the environment
  (PMPA_NOC, PMPA_NOASM, PJA_NOASM, PJA_NOAVX2, and the vendored PPA's
  PPA_NOC) are put back to their defaults when the library loads: a host's
  environment must not change anything (the streams are the same either
  way, only the speed). PPA's PPA_NOSSE41 has no setter to put it back: it
  too changes only the speed. PPA's test settings, which would change its
  streams, pmpacodec puts back for the command and the library alike. }
library pmpa;

{$mode objfpc}{$H+}

uses
  {$ifdef unix}cthreads,{$endif}{$ifdef windows}pjaheap,{$endif}
  Classes, SysUtils, pmpablake3, pmpacpu, pmpaformat, pmpacodec, pmpapack, pmpac, pmpasysinfo, pmpastage, pmpareserve, pjamodel, ppasysinfo;

{$L pmpafilter.o}
{$L pmpa7z.o}

const
  PMPA_OK = 0;
  PMPA_E_NOT_TAKEN = 1;
  PMPA_E_DATA = 2;
  PMPA_E_MEMORY = 3;
  PMPA_E_ARG = 6;
  PMPA_E_VERSION = 7;
  { pmpa_decompress's own cap on an original's size }
  MAX_ORIGINAL = QWord(1) shl 31;
  VERSION_TEXT: PChar = 'pmpa ' + PMPA_VERSION;

type
  {$packrecords c}
  { pmpafilter.c's job_t: a file to compress, or a stream to decompress }
  TJob = record
    input: PByte;
    size, expected: SizeUInt;
    output: PByte;
    outSize: SizeUInt;
    ok, threads: LongInt;
    done: LongInt;
    { decoding, not ok: 1 when the stream is of a later version
      (PMPA_E_VERSION), 2 when there was no memory for it (PMPA_E_MEMORY) }
    cause: LongInt;
  end;
  PJob = ^TJob;
  { pmpafilter.c's host_t }
  THost = record
    alloc: function(size: SizeUInt): Pointer; cdecl;
    release: procedure(p: Pointer); cdecl;
    poolOpen: function(threads, packing: LongInt): Pointer; cdecl;
    poolSubmit: procedure(pool: Pointer; job: PJob); cdecl;
    poolWait: procedure(pool: Pointer; job: PJob); cdecl;
    poolClose: procedure(pool: Pointer); cdecl;
  end;
  {$packrecords default}
  TReadFn = function(ctx, buf: Pointer; size: SizeUInt): PtrInt; cdecl;
  TWriteFn = function(ctx: Pointer; buf: Pointer; size: SizeUInt): LongInt; cdecl;

procedure pmpafilter_host(constref h: THost); cdecl; external;
function pmpafilter_encode(read: TReadFn; readCtx: Pointer; write: TWriteFn; writeCtx: Pointer;
  threads: LongInt): LongInt; cdecl; external;
function pmpafilter_decode(read: TReadFn; readCtx: Pointer; write: TWriteFn; writeCtx: Pointer;
  threads: LongInt): LongInt; cdecl; external;

type
  { pmpa7z.c's host7z_t }
  THost7z = record
    bstr: function(bytes: Pointer; len: LongWord): Pointer; cdecl;
    alloc: function(size: SizeUInt): Pointer; cdecl;
    release: procedure(p: Pointer); cdecl;
    threads: LongInt;
    room: function: LongInt; cdecl;
  end;
  { 7-Zip's calling convention for its exports and interfaces }
  HRESULT = LongInt;

procedure pmpa7z_host(constref h: THost7z); cdecl; external;
function pmpa7z_GetNumberOfMethods(n: PLongWord): HRESULT; cdecl; external;
function pmpa7z_GetMethodProperty(index, prop: LongWord; v: Pointer): HRESULT; cdecl; external;
function pmpa7z_CreateDecoder(index: LongWord; iid: Pointer; out obj: Pointer): HRESULT; cdecl; external;
function pmpa7z_CreateEncoder(index: LongWord; iid: Pointer; out obj: Pointer): HRESULT; cdecl; external;
function pmpa7z_CreateObject(clsid, iid: Pointer; out obj: Pointer): HRESULT; cdecl; external;
function pmpa7z_GetModuleProp(prop: LongWord; v: Pointer): HRESULT; cdecl; external;

{$ifdef windows}
function SysAllocStringByteLen(s: Pointer; len: LongWord): Pointer; stdcall; external 'oleaut32.dll';

function MakeBstr(bytes: Pointer; len: LongWord): Pointer; cdecl;
begin
  Result := SysAllocStringByteLen(bytes, len);
end;
{$else}
function malloc(size: SizeUInt): Pointer; cdecl; external 'c';

{ 7-Zip's BSTR outside Windows (CPP/Common/MyWindows.cpp): from malloc, a
  32-bit byte count, the bytes, and two zero bytes; 7-Zip frees it }
function MakeBstr(bytes: Pointer; len: LongWord): Pointer; cdecl;
var p: PByte;
begin
  p := malloc(SizeUInt(len) + 4 + 4);
  if p = nil then Exit(nil);
  PLongWord(p)^ := len;
  Result := p + 4;
  if len > 0 then Move(bytes^, Result^, len);
  FillChar((p + 4 + len)^, 4, 0);
end;
{$endif}

{ pmpa7z.c asks it first in every call of 7-Zip's that makes something }
function CallRoom: LongInt; cdecl;
begin
  Result := Ord(RoomForCall);
end;

function HostAlloc(size: SizeUInt): Pointer; cdecl;
begin
  try
    Result := GetMem(size);
  except
    Result := nil;
  end;
end;

procedure HostRelease(p: Pointer); cdecl;
begin
  FreeMem(p);
end;

{ bytes -> a fresh buffer for the caller, nil when there is no memory; one
  byte more, so that an empty result is not a null pointer }
function Hand(const b: TBytes; out output: PByte; out outSize: SizeUInt): Boolean;
begin
  outSize := Length(b);
  output := HostAlloc(outSize + 1);
  Result := output <> nil;
  if Result and (outSize > 0) then Move(b[0], output^, outSize);
end;

function InBytes(input: PByte; size: SizeUInt): TBytes;
begin
  Result := nil;
  SetLength(Result, size);
  if size > 0 then Move(input^, Result[0], size);
end;

{ PJA's codec (the covers' JPEGs) keeps its models in threadvars, about 18
  MB, which nothing frees when a host's thread ends: given back at the end
  of every call that may have used them }
procedure GiveBackModels;
begin
  try
    ReleaseThreadModels;
  except
  end;
end;

{ a caller's thread count: 1 to 64, as the 7-Zip plugin takes them; the
  filter keeps 8 jobs a thread, and a count past that would overflow }
function Threads1to64(threads: LongInt): LongInt;
begin
  if threads < 1 then Result := 1
  else if threads > 64 then Result := 64
  else Result := threads;
end;

{ one of the filter's jobs. Encoding: the run as PMPA's codec stream
  (verified), not ok when PMPA does not take it. Decoding: the run back, of
  `expected` bytes. }
procedure RunJob(var j: TJob; packing: Boolean; threads: Integer);
var b: TBytes; dec: TDecodeStatus;
begin
  j.output := nil; j.outSize := 0; j.ok := 0; j.cause := 0;
  try
    if packing then begin
      if EncodeFile(InBytes(j.input, j.size), b, threads) <> esOk then Exit;
    end else begin
      dec := DecodeFile(InBytes(j.input, j.size), Int64(j.expected), b, threads);
      if dec <> dsOk then begin
        if dec = dsFutureVersion then j.cause := 1;
        Exit;
      end;
      if Length(b) <> Int64(j.expected) then Exit;
    end;
    if Hand(b, j.output, j.outSize) then j.ok := 1
    else if not packing then j.cause := 2;
  except
    { no memory for the input's copy (decoding: an error of its own, not
      damage; encoding: the file stays among the raw bytes) }
    on EOutOfMemory do begin
      if j.output <> nil then FreeMem(j.output);
      j.output := nil; j.ok := 0;
      if not packing then j.cause := 2;
    end;
    else begin
      if j.output <> nil then FreeMem(j.output);
      j.output := nil; j.ok := 0;
    end;
  end;
end;

type
  { the filter's pool: threads that take the jobs in the order they come
    and run them; the filter waits for each one in its own order }
  TPool = class;
  TPoolThread = class(TThread)
    pool: TPool;
    procedure Execute; override;
  end;
  TPool = class
    lock: TRTLCriticalSection;
    work, finished: PRTLEvent;
    queue: array of PJob;
    head, count: Integer;
    stop, packing: Boolean;
    workers: array of TPoolThread;
    function Take(out j: PJob): Boolean;
  end;

{ the next job, or nil; False when the pool is closing and nothing is left }
function TPool.Take(out j: PJob): Boolean;
begin
  EnterCriticalSection(lock);
  j := nil;
  if head < count then begin j := queue[head]; Inc(head); end;
  if head = count then begin head := 0; count := 0; end;
  Result := (j <> nil) or not stop;
  LeaveCriticalSection(lock);
end;

procedure TPoolThread.Execute;
var j: PJob;
begin
  while pool.Take(j) do
    if j = nil then RTLEventWaitFor(pool.work, 20)
    else begin
      RunJob(j^, pool.packing, j^.threads);
      InterLockedExchange(j^.done, 1);
      RTLEventSetEvent(pool.finished);
    end;
  GiveBackModels;
end;

function OpenPool(threads, packing: LongInt): Pointer; cdecl;
var p: TPool; k: Integer; room: Pointer;
begin
  Result := nil;
  p := nil;
  try
    threads := Threads1to64(threads);
    p := TPool.Create;
    InitCriticalSection(p.lock);
    p.work := RTLEventCreate;
    p.finished := RTLEventCreate;
    p.packing := packing <> 0;
    SetLength(p.queue, 64);
    SetLength(p.workers, threads);
    { a thread the system refuses (a host at its limit): the pool goes on
      with the ones it gave; with none, the failure below }
    for k := 0 to threads - 1 do begin
      try
        if not HoldRoom(room) then raise EThread.Create('no memory for a thread');
        OurThread(True);
        try
          p.workers[k] := TPoolThread.Create(True);
        except
          OurThread(False);
          if room <> nil then ThreadStarting(room);
          raise;
        end;
        OurThread(False);
        ThreadBegun;
      except
        on EThread do begin
          if k = 0 then raise;
          SetLength(p.workers, k);
          Break;
        end;
      end;
      p.workers[k].pool := p;
      ThreadStarting(room);
      p.workers[k].Start;
      ThreadStarted;
    end;
    Result := p;
  except
    { the workers started before the failure: stopped and freed, or they
      would wait on a pool nobody holds }
    if p <> nil then begin
      p.stop := True;
      for k := 0 to High(p.workers) do
        if p.workers[k] <> nil then begin
          RTLEventSetEvent(p.work);
          if not p.workers[k].Suspended then p.workers[k].WaitFor;
          p.workers[k].Free;
        end;
    end;
    Result := nil;
  end;
end;

procedure SubmitJob(pool: Pointer; job: PJob); cdecl;
var p: TPool;
begin
  p := TPool(pool);
  EnterCriticalSection(p.lock);
  if p.count = Length(p.queue) then
    try
      SetLength(p.queue, 2 * Length(p.queue));
    except
      { no memory for a longer queue: this one here and now }
      LeaveCriticalSection(p.lock);
      RunJob(job^, p.packing, job^.threads);
      GiveBackModels;
      InterLockedExchange(job^.done, 1);
      Exit;
    end;
  p.queue[p.count] := job;
  Inc(p.count);
  LeaveCriticalSection(p.lock);
  RTLEventSetEvent(p.work);
end;

procedure WaitJob(pool: Pointer; job: PJob); cdecl;
begin
  while InterLockedCompareExchange(job^.done, 1, 1) = 0 do
    RTLEventWaitFor(TPool(pool).finished, 20);
end;

procedure ClosePool(pool: Pointer); cdecl;
var p: TPool; k: Integer;
begin
  p := TPool(pool);
  EnterCriticalSection(p.lock);
  p.stop := True;
  LeaveCriticalSection(p.lock);
  for k := 0 to High(p.workers) do begin
    RTLEventSetEvent(p.work);
    p.workers[k].WaitFor;
    p.workers[k].Free;
  end;
  RTLEventDestroy(p.work);
  RTLEventDestroy(p.finished);
  DoneCriticalSection(p.lock);
  p.Free;
end;

function pmpa_version: PChar; cdecl;
begin
  Result := VERSION_TEXT;
end;

{ pmpa_compress and pmpa_decompress run the codec on the caller's thread,
  in functions of their own: RoomForCall comes before any array.
  out and outSize are pointers, not out parameters, so that a null one is
  an error and not a crash. }
function DoCompress(input: PByte; size: SizeUInt; output: PPByte; outSize: PSizeUInt;
                    threads: LongInt): LongInt;
var pmpa: TBytes; r: TPackResult;
begin
  try
    try
      { not MPEG audio, empty, not made smaller, or (a bug) not given back:
        the caller keeps the bytes its own way }
      if size = 0 then Exit(PMPA_E_NOT_TAKEN);
      r := Pack(InBytes(input, size), pmpa, '', threads);
      if not r.Ok or r.stored then Exit(PMPA_E_NOT_TAKEN);
      if Hand(pmpa, output^, outSize^) then Result := PMPA_OK else Result := PMPA_E_MEMORY;
    finally
      GiveBackModels;
    end;
  except
    Result := PMPA_E_MEMORY;
  end;
end;

function pmpa_compress(input: PByte; size: SizeUInt; output: PPByte; outSize: PSizeUInt;
                       threads: LongInt): LongInt; cdecl;
begin
  if (output = nil) or (outSize = nil) then Exit(PMPA_E_ARG);
  output^ := nil; outSize^ := 0;
  if (input = nil) and (size > 0) then Exit(PMPA_E_ARG);
  if not RoomForCall then Exit(PMPA_E_MEMORY);
  Result := DoCompress(input, size, output, outSize, Threads1to64(threads));
end;

function DoDecompress(input: PByte; size: SizeUInt; output: PPByte; outSize: PSizeUInt;
                      maxSize: SizeUInt; threads: LongInt): LongInt;
var original: TBytes; r: TPackResult; cap: QWord; h: THash16;
begin
  cap := MAX_ORIGINAL;
  if (maxSize > 0) and (maxSize < cap) then cap := maxSize;
  try
    try
      r := Unpack(InBytes(input, size), cap, original, h, threads);
      if r.Ok then begin
        if Hand(original, output^, outSize^) then Result := PMPA_OK else Result := PMPA_E_MEMORY;
      end
      else if r.err = ukTooLarge then Result := PMPA_E_MEMORY
      { a newer PMPA's .pmpa, or codec stream inside it }
      else if ((r.err = ukFormat) and (r.fmt.err = peFutureVersion)) or
              ((r.err = ukCodec) and (r.dec = dsFutureVersion)) then Result := PMPA_E_VERSION
      { the size or the hash not the .pmpa's included: what Unpack gave is
        not handed out }
      else Result := PMPA_E_DATA;
    finally
      GiveBackModels;
    end;
  except
    Result := PMPA_E_MEMORY;
  end;
end;

function pmpa_decompress(input: PByte; size: SizeUInt; output: PPByte; outSize: PSizeUInt;
                         maxSize: SizeUInt; threads: LongInt): LongInt; cdecl;
begin
  if (output = nil) or (outSize = nil) then Exit(PMPA_E_ARG);
  output^ := nil; outSize^ := 0;
  if (input = nil) and (size > 0) then Exit(PMPA_E_ARG);
  if not RoomForCall then Exit(PMPA_E_MEMORY);
  Result := DoDecompress(input, size, output, outSize, maxSize, Threads1to64(threads));
end;

procedure pmpa_free(p: Pointer); cdecl;
begin
  FreeOrLater(p);
end;

function pmpa_filter_encode(read: TReadFn; readCtx: Pointer; write: TWriteFn; writeCtx: Pointer;
                           threads: LongInt): LongInt; cdecl;
begin
  if not RoomForCall then Exit(PMPA_E_MEMORY);
  try
    Result := pmpafilter_encode(read, readCtx, write, writeCtx, Threads1to64(threads));
  except
    Result := PMPA_E_MEMORY;
  end;
end;

function pmpa_filter_decode(read: TReadFn; readCtx: Pointer; write: TWriteFn; writeCtx: Pointer;
                           threads: LongInt): LongInt; cdecl;
begin
  if not RoomForCall then Exit(PMPA_E_MEMORY);
  try
    Result := pmpafilter_decode(read, readCtx, write, writeCtx, Threads1to64(threads));
  except
    Result := PMPA_E_MEMORY;
  end;
end;

{ the 7-Zip plugin's exports: STDAPI, __stdcall on Windows x86 }
function GetNumberOfMethods(n: PLongWord): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_GetNumberOfMethods(n);
end;

function GetMethodProperty(index, prop: LongWord; v: Pointer): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_GetMethodProperty(index, prop, v);
end;

function CreateDecoder(index: LongWord; iid: Pointer; out obj: Pointer): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_CreateDecoder(index, iid, obj);
end;

function CreateEncoder(index: LongWord; iid: Pointer; out obj: Pointer): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_CreateEncoder(index, iid, obj);
end;

function CreateObject(clsid, iid: Pointer; out obj: Pointer): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_CreateObject(clsid, iid, obj);
end;

function GetModuleProp(prop: LongWord; v: Pointer): HRESULT; {$ifdef windows}stdcall{$else}cdecl{$endif};
begin
  Result := pmpa7z_GetModuleProp(prop, v);
end;

var host: THost; host7z: THost7z;

exports
  pmpa_version, pmpa_compress, pmpa_decompress, pmpa_free, pmpa_filter_encode, pmpa_filter_decode,
  GetNumberOfMethods, GetMethodProperty, CreateDecoder, CreateEncoder, CreateObject, GetModuleProp;

begin
  InstallReserve({$ifdef windows}True{$endif});
  IsMultiThread := True;
  { the paths and the C, whatever the host's environment says (the streams
    are the same on every one: only the speed changes) }
  UseCLoops;
  if CpuPathSupported(cpAvx2) then SetCpuPath(cpAvx2)
  else if CpuPathSupported(cpSse41) then SetCpuPath(cpSse41)
  else SetCpuPath(cpPlain);
  ppasysinfo.SetCodePath(ppasysinfo.cpC);
  StagesOn := False;
  host.alloc := @HostAlloc;
  host.release := @HostRelease;
  host.poolOpen := @OpenPool;
  host.poolSubmit := @SubmitJob;
  host.poolWait := @WaitJob;
  host.poolClose := @ClosePool;
  pmpafilter_host(host);
  host7z.bstr := @MakeBstr;
  host7z.alloc := @HostAlloc;
  host7z.release := @pmpa_free;
  host7z.room := @CallRoom;
  { 7-Zip on 32 bits: fewer, each run's models and its band take memory }
  host7z.threads := CpuCount;
  if host7z.threads > 8 then host7z.threads := 8;
  if (SizeOf(Pointer) = 4) and (host7z.threads > 2) then host7z.threads := 2;
  pmpa7z_host(host7z);
end.
