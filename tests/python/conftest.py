import sys
from typing import TextIO

# Chạy với -s thì print đi thẳng ra console; console Windows không phải UTF-8 sẽ
# làm print tiếng Việt ném UnicodeEncodeError (lỗi môi trường, không phải lỗi compiler).
# Đặt lại luồng gốc sang UTF-8, ký tự không mã hóa được thì thay thế thay vì ném lỗi.


def _force_utf8(stream: TextIO | None) -> None:
    if stream is None or not hasattr(stream, "reconfigure"):
        return
    encoding = (getattr(stream, "encoding", "") or "").lower().replace("-", "")
    if encoding != "utf8":
        stream.reconfigure(encoding="utf-8", errors="replace")


_force_utf8(sys.__stdout__)
_force_utf8(sys.__stderr__)
