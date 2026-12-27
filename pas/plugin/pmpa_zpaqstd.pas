{ pmpa_zpaqstd: PMPA as a zpaq-std plugin for -sa / -sat / -sae (codecs for
  specific formats), on zpaq-std's plugin ABI 1 (compressors/plug/zs_codec.h
  in YadeWira/zpaq-std). Shaped as POA's, PPA's and PJA's.

    pas/plugin/build.sh <out dir>   -> pmpa.so, pmpa.dll (64 bits), pmpa32.dll

  zpaq-std looks for codecs/pmpa.so (codecs\pmpa.dll) next to its binary.

  One codec, pmpa1: a file of MPEG audio (Layer I, II or III) as pmpa1's
  stream (pmpacodec's Pmpa1Encode: PMPA's coder with one band and the ID3v2
  tags as bytes, what the ZPAQL decoder reads). Its name is frozen with that
  stream and its ZPAQL decoder: a new stream or a new decoder is a new name,
  and pmpa1 stays here to read.

  Exported C functions:
  - zpaqstd_codecs_v1(i): pmpa1 at 0, NULL past it; zpaqstd_codec_v1: pmpa1.
    compress() gets a file's block (the file, and zpaq-std's list of
    fragments after it when the file is alone or the last of its group) and
    gives back pmpa1's stream: the bytes after the last frame ride in it as
    any others. It does not verify the stream itself: zpaq-std decodes every
    block (-sa: with this plugin's decompress, -sat: also with the ZPAQL)
    and compares before writing it. What pmpa1 does not take, or does not
    make smaller, is refused (ZS_ERR_DATA), and zpaq-std compresses it as -m
    says. data(ZS_DATA_ZPAQL_ARGS) is the ZPAQL decoder (pmpa1zpaql.inc,
    from pas/plugin/zpaql/ through tools/zpaql/gen_pmpadec.py), which every
    block carries so that any zpaq reads it without this plugin; its config
    is comp 0 0 22 $3 0, M from query(ZS_QUERY_ZPAQL_ARGS), the stream's
    first byte. data(ZS_DATA_ZPAQL) is NULL, so that a zpaq-std that cannot
    fill $3 uses none. The decoder starts afresh after each segment, so
    query(ZS_QUERY_SEGMENTS) says 1: several files may share a block;
    query(ZS_QUERY_WEIGHT) is a file's size, query(ZS_QUERY_GROUP_WEIGHT)
    PMPA1_GROUP_WEIGHT. data(ZS_DATA_INFO) is the card zpaq-std shows.
  - zpaqstd_detect_v1: Pmpa1Takes: 1 if pmpa1 takes the file, 2 for MPEG
    audio too large for it (for +rcmd), 0 for anything else; by its bytes
    only. No global state: several threads may ask at once.
  - zpaqstd_threads_v1(n): accepted; pmpa1 codes a file with one thread.
  Levels: one stream, so one level (1).
  CONTRACT with zpaq-std: the library field starts with "pmpa1: PMPA stream,
  MPEG audio" for as long as this codec writes and reads that stream. }
library pmpa_zpaqstd;

{$mode objfpc}{$H+}

uses
  {$ifdef unix}cthreads,{$endif}{$ifdef windows}pjaheap,{$endif}
  SysUtils, pmpac, pmpareserve, pmpacodec;

{$I pmpa1zpaql.inc}

const
  ZS_CODEC_ABI = 1;
  ZS_ERR_DATA = -1;
  ZS_ERR_MEMORY = -2;
  ZS_QUERY_ZPAQL_ARGS = 2;
  ZS_QUERY_SEGMENTS = 3;
  ZS_QUERY_WEIGHT = 4;
  ZS_QUERY_GROUP_WEIGHT = 5;
  ZS_DATA_ZPAQL = 2;
  ZS_DATA_INFO = 3;
  ZS_DATA_ZPAQL_ARGS = 4;
  MAX_BLOCK = SizeUInt(PMPA1_MAX);
  PMPA1_LEVEL = 1;
  { a group of files in one block: at most this many bytes, so that a zpaq
    without the plugin decodes no block for much longer than one file
    (the ZPAQL decodes MPEG audio at about 200 KB/s) }
  PMPA1_GROUP_WEIGHT = 8 shl 20;

type
  {$packrecords c}
  TBoundFn      = function(n: SizeUInt; level: LongInt): SizeUInt; cdecl;
  TCompressFn   = function(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt;
                           level: LongInt): Int64; cdecl;
  TDecompressFn = function(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt;
                           param: LongInt): Int64; cdecl;
  TQueryFn      = function(what: LongInt; src: Pointer; n: SizeUInt): Int64; cdecl;
  TDataFn       = function(what: LongInt; size: PSizeUInt): Pointer; cdecl;
  TZsCodec = record
    abi: LongInt;
    name: PChar;
    library_: PChar;
    min_level, max_level: LongInt;
    bound: TBoundFn;
    compress_: TCompressFn;
    decompress_: TDecompressFn;
    query: TQueryFn;
    data: TDataFn;
  end;
  PZsCodec = ^TZsCodec;
  {$packrecords default}

procedure zpaqstd_threads_v1(n: LongInt); cdecl;
begin
end;

function AsBytes(src: Pointer; n: SizeUInt): TBytes;
begin
  Result := nil;
  SetLength(Result, n);
  if n > 0 then Move(src^, Result[0], n);
end;

{ the stream is the file modelled; a file it does not make smaller is
  still a stream (zpaq-std keeps the block only if it wins) }
function CodecBound(n: SizeUInt; level: LongInt): SizeUInt; cdecl;
begin
  if n > MAX_BLOCK then Exit(0);
  Result := n + n div 2 + 65536;
end;

{ in functions of their own, as detection: RoomForCall (pmpareserve) comes
  before any array }
function DoCompress(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt): Int64;
var
  stream: TBytes;
begin
  try
    if not Pmpa1Encode(AsBytes(src, n), stream) then Exit(ZS_ERR_DATA);
    if SizeUInt(Length(stream)) > cap then Exit(ZS_ERR_DATA);
    if Length(stream) > 0 then Move(stream[0], dst^, Length(stream));
    Result := Length(stream);
  except
    on EOutOfMemory do Result := ZS_ERR_MEMORY;
    on Exception do Result := ZS_ERR_DATA;
  end;
end;

function CodecCompress(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt; level: LongInt): Int64; cdecl;
begin
  if (n > MAX_BLOCK) or (src = nil) then Exit(ZS_ERR_DATA);
  if not RoomForCall then Exit(ZS_ERR_MEMORY);
  Result := DoCompress(src, n, dst, cap);
end;

function DoDecompress(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt): Int64;
var
  data: TBytes;
begin
  try
    if not Pmpa1Decode(AsBytes(src, n), cap, data) or (SizeUInt(Length(data)) <> cap) then Exit(ZS_ERR_DATA);
    if Length(data) > 0 then Move(data[0], dst^, Length(data));
    Result := Length(data);
  except
    on EOutOfMemory do Result := ZS_ERR_MEMORY;
    on Exception do Result := ZS_ERR_DATA;
  end;
end;

function CodecDecompress(src: Pointer; n: SizeUInt; dst: Pointer; cap: SizeUInt; param: LongInt): Int64; cdecl;
begin
  if (n > MAX_BLOCK) or (cap > MAX_BLOCK) or (src = nil) then Exit(ZS_ERR_DATA);
  if not RoomForCall then Exit(ZS_ERR_MEMORY);
  Result := DoDecompress(src, n, dst, cap);
end;

function CodecQuery(what: LongInt; src: Pointer; n: SizeUInt): Int64; cdecl;
begin
  Result := -1;
  case what of
    ZS_QUERY_SEGMENTS: Result := 1;
    ZS_QUERY_GROUP_WEIGHT: Result := PMPA1_GROUP_WEIGHT;
    ZS_QUERY_WEIGHT: Result := n;
    ZS_QUERY_ZPAQL_ARGS:
      if (src <> nil) and (n >= PMPA1_HEADER) then Result := PByte(src)^;
  end;
end;

function zpaqstd_detect_v1(codecName: PChar; src: Pointer; n: SizeUInt): LongInt; cdecl;
begin
  Result := 0;
  if (codecName = nil) or (src = nil) or (n > SizeUInt(High(PtrInt))) then Exit;
  if StrComp(codecName, 'pmpa1') <> 0 then Exit;
  if not RoomForCall then Exit;
  try
    Result := Pmpa1Takes(src, n);
  except
    Result := 0;
  end;
end;

const
  PMPA1_INFO: AnsiString =
    'name=pmpa1'#10 +
    'version=' + PMPA_VERSION + ' (pmpa1 stream)'#10 +
    'author=Yade Bravo (YadeWira)'#10 +
    'repo=https://github.com/YadeWira/PMPA'#10 +
    'license=MIT'#10 +
    'commit=' + {$I %PMPA_COMMIT%} + #10 +
    'format=PMPA''s coder stream of a file of MPEG audio (MPEG-1, 2 and 2.5, Layers I, II and III): ' +
    'each frame read down to its quantized values and coded with PMPA''s model, the rest as bytes'#10 +
    'notes=lossless: the original rebuilt byte for byte; no cover recompression (PMPA''s own format ' +
    'has it); ZPAQL config comp 0 0 22 $3 0 (M from the query)'#10 +
    'fallback_ma=bzip3:9,zstd:19,deflate:12,uflzma2:11,lz6hc:15'#10 +
    'fallback_m=5,4,3,2,1'#10;

function CodecData(what: LongInt; size: PSizeUInt): Pointer; cdecl;
begin
  if what = ZS_DATA_ZPAQL_ARGS then
  begin
    if size <> nil then size^ := Length(PMPA1_ZPAQL) + 1;
    Exit(PAnsiChar(PMPA1_ZPAQL));
  end;
  if what = ZS_DATA_INFO then
  begin
    if size <> nil then size^ := Length(PMPA1_INFO);
    Exit(PAnsiChar(PMPA1_INFO));
  end;
  if size <> nil then size^ := 0;
  Result := nil;
end;

const
  ZsCodec: TZsCodec = (
    abi: ZS_CODEC_ABI;
    name: 'pmpa1';
    library_: 'pmpa1: PMPA stream, MPEG audio (YadeWira/PMPA)';
    min_level: PMPA1_LEVEL;
    max_level: PMPA1_LEVEL;
    bound: @CodecBound;
    compress_: @CodecCompress;
    decompress_: @CodecDecompress;
    query: @CodecQuery;
    data: @CodecData
  );

function zpaqstd_codec_v1: PZsCodec; cdecl;
begin
  Result := @ZsCodec;
end;

function zpaqstd_codecs_v1(i: LongInt): PZsCodec; cdecl;
begin
  if i = 0 then Result := @ZsCodec else Result := nil;
end;

{$ifdef darwin}
exports
  zpaqstd_codec_v1 name '_zpaqstd_codec_v1',
  zpaqstd_codecs_v1 name '_zpaqstd_codecs_v1',
  zpaqstd_detect_v1 name '_zpaqstd_detect_v1',
  zpaqstd_threads_v1 name '_zpaqstd_threads_v1';
{$else}
exports
  zpaqstd_codec_v1 name 'zpaqstd_codec_v1',
  zpaqstd_codecs_v1 name 'zpaqstd_codecs_v1',
  zpaqstd_detect_v1 name 'zpaqstd_detect_v1',
  zpaqstd_threads_v1 name 'zpaqstd_threads_v1';
{$endif}

begin
  InstallReserve({$ifdef windows}True{$endif});
end.
