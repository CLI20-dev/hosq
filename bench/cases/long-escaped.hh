#pragma once

#include "cases/long-ascii.hh"

namespace hosq_bench {

inline auto long_escaped() -> PlainDoc { return access_logs(true); }

}  // namespace hosq_bench
