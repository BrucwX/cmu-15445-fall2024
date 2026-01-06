//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// lru_k_replacer.cpp
//
// Identification: src/buffer/lru_k_replacer.cpp
//
// Copyright (c) 2015-2022, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "buffer/lru_k_replacer.h"
#include "common/exception.h"

namespace bustub {

LRUKReplacer::LRUKReplacer(size_t num_frames, size_t k) : max_size_(num_frames), k_(k) {}

auto LRUKReplacer::Evict() -> std::optional<frame_id_t> {
  std::lock_guard<std::mutex> lock(latch_);

  // 优先淘汰cache_his 从尾巴开始淘汰
  if (!cache_his_.empty()) {
    page p = GetPageFromHis();
    DeleteFromHis();
    return p->fid_;
  }

  // 再淘汰cache_k
  if (!cache_k_.empty()) {
    page p = GetPageFromK();
    DeleteFromK();
    return p->fid_;
  }

  // no frames can be evicted.
  return std::nullopt;
}

void LRUKReplacer::RecordAccess(frame_id_t frame_id, AccessType access_type) {
  std::lock_guard<std::mutex> lock(latch_);

  if (frame_id > static_cast<frame_id_t>(max_size_)) {
    throw std::logic_error("Frame_id is invalid.");
  }

  // 访问的是常驻
  if (mp_unevi_.find(frame_id) != mp_unevi_.end()) {
    mp_unevi_[frame_id]->Insert(current_timestamp_);
  } else if (mp_k_.find(frame_id) != mp_k_.end()) {  // 访问的是非常驻,且在k集合
    // 取出页面
    page page_item = GetPageFromK(frame_id);
    // 从k中删除页面
    DeleteFromK(page_item);
    // 更新页面
    page_item->Insert(current_timestamp_);
    // 插入页面
    Insert2K(page_item);
  } else if (mp_his_.find(frame_id) != mp_his_.end()) {  // 访问的是非常驻,且在his链表
    // 取出页面
    page page_item = GetPageFromHis(frame_id);
    // 从his中删除页面
    DeleteFromHis(page_item);
    // 更新页面
    page_item->Insert(current_timestamp_);
    // 插入k集合
    if (page_item->CouldMove2K()) {
      Insert2K(page_item);
    } else {  // 更新到his链表
      Insert2His(page_item);
    }
  } else if ((pin_size_ + evi_size_) < max_size_) {  // 如果都不在，且不需要置换
    Insert2Pin(frame_id);
  } else if ((pin_size_ + evi_size_) == max_size_) {  // 如果都不在，且需要置换
    Insert2Pin(frame_id);
    if (!cache_k_.empty()) {
      DeleteFromK();
    } else if (!cache_his_.empty()) {
      DeleteFromHis();
    } else {
      throw std::logic_error("RecordAccess(): No victim chosen but replacement is needed.");
    }
  } else {
    throw std::logic_error("RecordAccess(): (pin_size_ + evi_size_) > max_size_.");
  }

  current_timestamp_++;
}

void LRUKReplacer::SetEvictable(frame_id_t frame_id, bool set_evictable) {
  std::lock_guard<std::mutex> lock(latch_);

  if (static_cast<size_t>(frame_id) >= max_size_) {
    throw std::logic_error("Frame_id is invalid.");
  }

  // 优先查三种 map
  auto it_his = mp_his_.find(frame_id);
  auto it_k = mp_k_.find(frame_id);
  auto it_pin = mp_unevi_.find(frame_id);

  if (set_evictable) {
    if (it_his != mp_his_.end() || it_k != mp_k_.end()) {
      return;  // 已经可淘汰
    }
    if (it_pin != mp_unevi_.end()) {
      page p = GetPageFromPin(frame_id);
      DeleteFromPin(p);
      if (p->CouldMove2K()) {
        Insert2K(p);
      } else {
        Insert2His(p);
      }
    }
    // 不存在的 frame 直接返回即可
  } else {
    if (it_his != mp_his_.end()) {
      page p = GetPageFromHis(frame_id);
      DeleteFromHis(p);
      Insert2Pin(p);
    } else if (it_k != mp_k_.end()) {
      page p = GetPageFromK(frame_id);
      DeleteFromK(p);
      Insert2Pin(p);
    }
    // 如果已经在 pin 中或不存在，直接返回
  }
}

void LRUKReplacer::Remove(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);

  if (frame_id > static_cast<frame_id_t>(max_size_)) {
    throw std::logic_error("Frame_id is invalid.");
  }

  if (mp_his_.find(frame_id) != mp_his_.end()) {
    page p = GetPageFromHis(frame_id);
    DeleteFromHis(p);
  } else if (mp_k_.find(frame_id) != mp_k_.end()) {
    page p = GetPageFromK(frame_id);
    DeleteFromK(p);
  } else if (mp_unevi_.find(frame_id) != mp_unevi_.end()) {
    throw std::logic_error("Try to remove a non-evictable frame");
  }
}

auto LRUKReplacer::Size() -> size_t {
  std::lock_guard<std::mutex> lock(latch_);
  return evi_size_;
}

/*
 * 根据frame_id得到page
 */
auto LRUKReplacer::GetPageFromK(frame_id_t frame_id) -> page {
  auto page_set_iter = mp_k_[frame_id];
  page page_item = *page_set_iter;
  return page_item;
}

/*
 *  得到应该从k中淘汰的page
 */
auto LRUKReplacer::GetPageFromK() -> page {
  page page_item = *cache_k_.begin();
  return page_item;
}

/*
 *  从k中插入page
 */
void LRUKReplacer::Insert2K(const page &page_item) {
  auto [iter_set, ok_set] = cache_k_.insert(page_item);
  mp_k_[page_item->fid_] = iter_set;
  evi_size_++;
}

/*
 *  从k中删除page
 */
void LRUKReplacer::DeleteFromK(const page &p) {
  auto page_set_iter = mp_k_[p->fid_];
  cache_k_.erase(page_set_iter);
  mp_k_.erase(p->fid_);
  evi_size_--;
}

/*
 *  从k中删除应该淘汰的page
 */
void LRUKReplacer::DeleteFromK() {
  page page_item = *cache_k_.begin();
  DeleteFromK(page_item);
}

/*
 *  从his中得到page
 */
auto LRUKReplacer::GetPageFromHis(frame_id_t frame_id) -> page {
  auto page_list_iter = mp_his_[frame_id];
  page page_item = *page_list_iter;
  return page_item;
}

/*
 *  从his中得到应该淘汰的page
 */
auto LRUKReplacer::GetPageFromHis() -> page {
  page page_item = *cache_his_.begin();
  return page_item;
}

/*
 *  往his插入page
 */
void LRUKReplacer::Insert2His(const page &p) {
  mp_his_[p->fid_] = cache_his_.insert(cache_his_.end(), p);
  evi_size_++;
}

/*
 *  从his删除page
 */
void LRUKReplacer::DeleteFromHis(const page &p) {
  auto page_list_iter = mp_his_[p->fid_];
  cache_his_.erase(page_list_iter);
  mp_his_.erase(p->fid_);
  evi_size_--;
}

/*
 *  从his删除应该淘汰的page
 */
void LRUKReplacer::DeleteFromHis() {
  page page_item = *cache_his_.begin();
  DeleteFromHis(page_item);
}

/*
 *  从pin搜索page
 */
auto LRUKReplacer::GetPageFromPin(frame_id_t frame_id) -> page { return mp_unevi_[frame_id]; }

/*
 *  往pin插入page
 */
void LRUKReplacer::Insert2Pin(const page &p) {
  mp_unevi_[p->fid_] = p;
  pin_size_++;
}

/*
 *  往pin插入page
 */
void LRUKReplacer::Insert2Pin(frame_id_t frame_id) {
  mp_unevi_[frame_id] = std::make_shared<Page>(frame_id, current_timestamp_, k_);
  pin_size_++;
}

/*
 *  从pin删除page
 */
void LRUKReplacer::DeleteFromPin(const page &p) {
  mp_unevi_.erase(p->fid_);
  pin_size_--;
}

}  // namespace bustub
