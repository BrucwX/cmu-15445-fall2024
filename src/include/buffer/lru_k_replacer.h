//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// lru_k_replacer.h
//
// Identification: src/include/buffer/lru_k_replacer.h
//
// Copyright (c) 2015-2022, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#pragma once

#include <limits>
#include <list>
#include <mutex>  // NOLINT
#include <optional>
#include <unordered_map>
#include <vector>

#include <memory>
#include <set>

#include "common/config.h"
#include "common/macros.h"

namespace bustub {

enum class AccessType { Unknown = 0, Lookup, Scan, Index };

/**
 * LRUKReplacer implements the LRU-k replacement policy.
 *
 * The LRU-k algorithm evicts a frame whose backward k-distance is maximum
 * of all frames. Backward k-distance is computed as the difference in time between
 * current timestamp and the timestamp of kth previous access.
 *
 * A frame with less than k historical references is given
 * +inf as its backward k-distance. When multiple frames have +inf backward k-distance,
 * classical LRU algorithm is used to choose victim.
 */
class LRUKReplacer {
 public:
  /**
   *
   * TODO(P1): Add implementation
   *
   * @brief a new LRUKReplacer.
   * @param num_frames the maximum number of frames the LRUReplacer will be required to store
   */
  explicit LRUKReplacer(size_t num_frames, size_t k);

  DISALLOW_COPY_AND_MOVE(LRUKReplacer);

  /**
   * TODO(P1): Add implementation
   *
   * @brief Destroys the LRUReplacer.
   */
  ~LRUKReplacer() = default;

  /**
   * TODO(P1): Add implementation
   *
   * @brief Find the frame with largest backward k-distance and evict that frame. Only frames
   * that are marked as 'evictable' are candidates for eviction.
   *
   * A frame with less than k historical references is given +inf as its backward k-distance.
   * If multiple frames have inf backward k-distance, then evict frame with earliest timestamp
   * based on LRU.
   *
   * Successful eviction of a frame should decrement the size of replacer and remove the frame's
   * access history.
   *
   * @param[out] frame_id id of frame that is evicted.
   * @return true if a frame is evicted successfully, false if no frames can be evicted.
   */
  auto Evict() -> std::optional<frame_id_t>;

  /**
   * TODO(P1): Add implementation
   *
   * @brief Record the event that the given frame id is accessed at current timestamp.
   * Create a new entry for access history if frame id has not been seen before.
   *
   * If frame id is invalid (ie. larger than replacer_size_), throw an exception. You can
   * also use BUSTUB_ASSERT to abort the process if frame id is invalid.
   *
   * @param frame_id id of frame that received a new access.
   * @param access_type type of access that was received. This parameter is only needed for
   * leaderboard tests.
   */
  void RecordAccess(frame_id_t frame_id, AccessType access_type = AccessType::Unknown);

  /**
   * TODO(P1): Add implementation
   *
   * @brief Toggle whether a frame is evictable or non-evictable. This function also
   * controls replacer's size. Note that size is equal to number of evictable entries.
   *
   * If a frame was previously evictable and is to be set to non-evictable, then size should
   * decrement. If a frame was previously non-evictable and is to be set to evictable,
   * then size should increment.
   *
   * If frame id is invalid, throw an exception or abort the process.
   *
   * For other scenarios, this function should terminate without modifying anything.
   *
   * @param frame_id id of frame whose 'evictable' status will be modified
   * @param set_evictable whether the given frame is evictable or not
   */
  void SetEvictable(frame_id_t frame_id, bool set_evictable);

  /**
   * TODO(P1): Add implementation
   *
   * @brief Remove an evictable frame from replacer, along with its access history.
   * This function should also decrement replacer's size if removal is successful.
   *
   * Note that this is different from evicting a frame, which always remove the frame
   * with largest backward k-distance. This function removes specified frame id,
   * no matter what its backward k-distance is.
   *
   * If Remove is called on a non-evictable frame, throw an exception or abort the
   * process.
   *
   * If specified frame is not found, directly return from this function.
   *
   * @param frame_id id of frame to be removed
   */
  void Remove(frame_id_t frame_id);

  /**
   * TODO(P1): Add implementation
   *
   * @brief Return replacer's size, which tracks the number of evictable frames.
   *
   * @return size_t
   */
  auto Size() -> size_t;

 private:
  class Page {
   public:
    Page(frame_id_t fid, size_t time, size_t k) : fid_(fid), history_(1, time), k_(k) {}
    frame_id_t fid_;
    std::list<size_t> history_;
    size_t k_;
    void Insert(size_t current_timestamp_) {
      history_.push_back(current_timestamp_);
      // 维护页面访问历史只有k个
      if (history_.size() > k_) {
        history_.pop_front();
      }
    }
    // 修复：添加尾随返回类型
    auto CouldMove2K() -> bool { return history_.size() == k_; }
  };

  using page = std::shared_ptr<Page>;

  // 修复：命名规范改为 PageCmp
  struct PageCmp {
    // 比较两个 Lnode 的第k先前次访问时间（就是 history_.front()）
    auto operator()(const page &a, const page &b) const -> bool {
      size_t t1 = a->history_.front();
      size_t t2 = b->history_.front();
      // 时间越早越优先
      if (t1 != t2) {
        return t1 < t2;
      }
      return a->fid_ < b->fid_;  // 防止相等时冲突，保证严格排序
    }
  };

  // evictable 且满k个的用
  std::set<page, PageCmp> cache_k_{PageCmp()};  // 注意这里也要改
  std::unordered_map<frame_id_t, std::set<page, PageCmp>::iterator> mp_k_;

  // 修复：添加尾随返回类型和const引用参数
  auto GetPageFromK(frame_id_t frame_id) -> page;
  void Insert2K(const page &p);     // 改为const引用
  void DeleteFromK(const page &p);  // 改为const引用
  // set维护从小到大排序 删头
  void DeleteFromK();
  auto GetPageFromK() -> page;

  // evictable 且 不满k个 用 list维护
  std::list<page> cache_his_;
  std::unordered_map<frame_id_t, std::list<page>::iterator> mp_his_;

  // 修复：添加尾随返回类型和const引用参数
  auto GetPageFromHis(frame_id_t frame_id) -> page;
  void Insert2His(const page &p);     // 改为const引用
  void DeleteFromHis(const page &p);  // 改为const引用
  // 每次尾插，删头
  void DeleteFromHis();
  auto GetPageFromHis() -> page;

  // unevictable
  std::unordered_map<frame_id_t, page> mp_unevi_;

  // 修复：添加尾随返回类型和const引用参数
  auto GetPageFromPin(frame_id_t frame_id) -> page;
  void Insert2Pin(const page &p);     // 改为const引用
  void DeleteFromPin(const page &p);  // 改为const引用
  void Insert2Pin(frame_id_t frame_id);

  // 当前时间戳
  size_t current_timestamp_{0};
  // 最大页数
  size_t max_size_;
  // 可淘汰页数
  size_t evi_size_{0};
  // 固定页数
  size_t pin_size_{0};
  // 历史记录
  size_t k_;
  std::mutex latch_;
};

}  // namespace bustub
