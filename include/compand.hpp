#pragma once
#include "asf.hpp"
#include "qmf.hpp"
namespace ac4 {
// A synchronized group can have distinct signal envelope boundaries.
bool synchronizedCompand(std::span<std::span<QmfSlot>> q,const CompandControl& control,unsigned lower,
                         std::span<const unsigned> upper,std::span<const unsigned> first,
                         std::span<const unsigned> last) noexcept;
bool compandSlots(std::span<std::span<QmfSlot>> q,const CompandControl& control,unsigned lower,
                  std::span<const unsigned> upper,unsigned begin,unsigned end) noexcept;
bool compand(std::span<QmfFrame> q,const CompandControl& control,unsigned lower,
             std::span<const unsigned> upper,unsigned begin,unsigned end) noexcept;
}
