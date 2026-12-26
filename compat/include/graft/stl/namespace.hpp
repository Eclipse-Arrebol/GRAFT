#pragma once

// Source compatibility for callers using the original include paths.
#include "graft/separator_tree.hpp"

namespace graft {
using CutTree = SeparatorTree;
}
namespace stl = graft;
