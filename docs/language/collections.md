# Collections

Autolang cung cấp sẵn `Array<T>`, `Map<K, V>` và `Set<T>` trong `stdlib` (auto-import) (tham chiếu source `043d51c`).

## Khởi tạo và bí danh

```kotlin
val nums = [1, 2, 3]
val empty: Array<String> = []
val scores = Map<String, Int>()
val tags = Set<String>()
```

Hỗ trợ scope builder `buildList { ... }`, `buildMap { ... }`, `buildSet { ... }`. Các bí danh phổ biến có sẵn như `List<T>`, `MutableList<T>`, `HashMap<K, V>`, `HashSet<T>`.

## Vòng lặp `for-in` và destructuring

`for-in` hỗ trợ `Array`, `Set`, `Map`, `String` và `Range` (với `..`, `until`, `step`).

```kotlin
for (item in items) {
    println(item)
}

for ((k, v) in scores) {
    println("${k}: ${v}")
}

val (first, second) = pair
```

Giới hạn: Không hỗ trợ protocol `Iterator` tùy chỉnh cho class người dùng (`ForNode.cpp:187-190`).

## Các hàm bậc cao đã kiểm chứng

Sử dụng cú pháp lambda `{ |x| expr }`:

```kotlin
val active = monitors.filter { |m| m.enabled }
val names = active.map { |m| m.name }.joinToString(",")
val total = active.sumOf { |m| m.latency }
val found = monitors.find { |m| m.name == "API" }
```

| Phương thức | `Array<T>` | `Map<K, V>` | `Set<T>` |
|---|---|---|---|
| `map`, `filter`, `any`, `all`, `none`, `count`, `contains`, `forEach` | Có | Có | Có |
| `first`, `firstOrNull`, `sorted`, `distinct`, `groupBy`, `sum`, `sumOf`, `min`, `max`, `joinToString` | Có | Không | Có |
| `reduce`, `fold`, `find`, `findIndex`, `indexOf`, `last`, `lastOrNull`, `take`, `takeLast`, `drop`, `dropLast`, `slice`, `sortedBy`, `reversed`, `associate`, `forEachIndexed` | Có | Không | Không |

Ghi chú: `Set<T>` hỗ trợ `associateBy`. `joinToString` có 5 overload trên cả `Array<T>` và `Set<T>`.
