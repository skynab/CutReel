#pragma once

#include <cstdint>
#include <functional>

namespace zaro {

/// Work over rows, spread across the machine's cores.
///
/// `body(first, last)` is called for pieces `[first, last)` that together
/// cover `[0, count)` exactly once, and this returns when every piece is done.
/// The calling thread does pieces too, so nothing waits idle.
///
/// For loops whose rows are independent: each piece writes only its own rows
/// and reads only what no piece writes. Then the result is the single loop's,
/// bit for bit, however the rows were split. That is the condition for putting
/// this under anything delivered, and the reason it splits by row rather than
/// by anything that would change the order of a sum.
///
/// A piece holds at least `minRows` rows, so work too small to be worth handing
/// to another thread -- a test's 64-pixel frame -- runs here with no handoff at
/// all. So does a call made from inside a piece: the cores are already busy
/// with the outer one.
///
/// `body` must not throw on another thread, where nothing could catch it; the
/// per-pixel loops this is for do not. One that throws on the calling thread
/// stops the rest being handed out and is rethrown once the pieces already
/// started have finished.
void parallelRows(std::int32_t count, std::int32_t minRows,
                  const std::function<void(std::int32_t first, std::int32_t last)>& body);

/// How many rows of an image this wide are worth a piece of their own: about
/// 16,000 pixels' worth, which dwarfs the cost of handing them over.
[[nodiscard]] std::int32_t rowsWorthAPiece(std::int32_t width);

/// The threads `parallelRows` spreads work over, the caller's included. One on
/// a single-core machine, where it runs everything in place.
[[nodiscard]] std::int32_t parallelThreads();

}  // namespace zaro
