#pragma once
#include <atomic>

namespace ps2 {
enum class ImportHint { hidden, available, copying, failed };
inline std::atomic<ImportHint> importHint{ImportHint::hidden};
}
