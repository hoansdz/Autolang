# `std/bytes`

`std/bytes` được **auto-import** (`LibraryConfig(true)`), cung cấp kiểu `Bytes` và các hàm mã hóa Base64, Hex, UTF-8 cùng thao tác nhị phân (tham chiếu source `043d51c`, `src/frontend/libs/bytes.cpp`).

## Base64, Hex và UTF-8

- Base64: `Bytes.toBase64(): String` (bí danh `encodeBase64()`), `static Bytes.fromBase64(base64: String): Bytes`.
- Hex: `Bytes.toHex(): String`, `static Bytes.fromHex(hex: String): Bytes`.
- UTF-8 / chuỗi:
  - `Bytes.toUtf8String(): String`
  - `Bytes.toString(): String`
  - `Bytes.decodeToString(startIndex: Int = 0, endIndex: Int = -1): String`
  - `String.toBytes(): Bytes`
  - `String.encodeToByteArray(startIndex: Int = 0, endIndex: Int = -1): Bytes`
  - `static String.fromBytes(bytes: Bytes): String`
- Số nguyên: `Int.toBigEndianBytes(): Bytes`.

## Đọc / ghi nhị phân (LE / BE)

- Int16: `readInt16LE(offset)`, `writeInt16LE(offset, value)`, `readInt16BE(offset)`, `writeInt16BE(offset, value)`
- Int32: `readInt32LE(offset)`, `writeInt32LE(offset, value)`, `readInt32BE(offset)`, `writeInt32BE(offset, value)`
- Int64: `readInt64LE(offset)`, `writeInt64LE(offset, value)`, `readInt64BE(offset)`, `writeInt64BE(offset, value)`
- Float: `readFloatLE(offset)`, `writeFloatLE(offset, value)`, `readFloatBE(offset)`, `writeFloatBE(offset, value)`

## Thao tác bộ đệm

`size`, `isEmpty`, `get`, `set`/`put`/`writeByte`, `clear`, `slice`/`subArray`, `copyFrom`, `copyOf`, `copyOfRange`, `fill`, `reverse`, `reversed`, `contains`, `indexOf`, `lastIndexOf`, `lastIndex`, `indices`, `equals`/`contentEquals`, `toByteArray`/`toList`, `xorWith`, `forEach`, `forEachIndexed`.
