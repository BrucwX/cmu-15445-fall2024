//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// b_plus_tree_insert_test.cpp
//
// Identification: test/storage/b_plus_tree_insert_test.cpp
//
// Copyright (c) 2015-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <algorithm>
#include <chrono>  // NOLINT
#include <cstdio>
#include <filesystem>
#include <functional>
#include <future>  // NOLINT
#include <iostream>
#include <random>
#include <thread>  // NOLINT
#include <list>

#include "buffer/buffer_pool_manager.h"

#include "storage/disk/disk_manager_memory.h"

#include "storage/b_plus_tree_utils.h"
#include "storage/index/b_plus_tree.h"

#include "gtest/gtest.h"
#include "test_util.h"  // NOLINT

namespace bustub {
using bustub::DiskManagerUnlimitedMemory;

// DISABLED_

bool BPlusTreeLockBenchmarkCall(size_t num_threads, int leaf_node_size, bool with_global_mutex) {
  bool success = true;
  std::vector<int64_t> insert_keys;

  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());
  auto *disk_manager = new DiskManagerMemory(256 << 10);  // 1GB
  auto *bpm = new BufferPoolManager(64, disk_manager);

  // allocate header_page
  page_id_t page_id = bpm->NewPage();

  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, leaf_node_size, 10);

  std::vector<std::thread> threads;

  const int keys_per_thread = 20000 / num_threads;
  const int keys_stride = 100000;
  std::mutex mtx;

  for (size_t i = 0; i < num_threads; i++) {
    auto func = [&tree, &mtx, i, keys_per_thread, with_global_mutex]() {
      GenericKey<8> index_key;
      RID rid;
      const auto end_key = keys_stride * i + keys_per_thread;
      for (auto key = i * keys_stride; key < end_key; key++) {
        int64_t value = key & 0xFFFFFFFF;
        rid.Set(static_cast<int32_t>(key >> 32), value);
        index_key.SetFromInteger(key);
        if (with_global_mutex) {
          mtx.lock();
        }
        tree.Insert(index_key, rid);
        if (with_global_mutex) {
          mtx.unlock();
        }
      }
    };
    auto t = std::thread(std::move(func));
    threads.emplace_back(std::move(t));
  }

  for (auto &thread : threads) {
    thread.join();
  }

  delete disk_manager;
  delete bpm;

  return success;
}

// helper function to launch multiple threads
template <typename... Args>
void LaunchParallelTest(uint64_t num_threads, Args &&...args) {
  std::vector<std::thread> thread_group;

  // Launch a group of threads
  for (uint64_t thread_itr = 0; thread_itr < num_threads; ++thread_itr) {
    thread_group.push_back(std::thread(args..., thread_itr));
  }

  // Join the threads with the main thread
  for (uint64_t thread_itr = 0; thread_itr < num_threads; ++thread_itr) {
    thread_group[thread_itr].join();
  }
}

// helper function to insert
void InsertHelper(BPlusTree<GenericKey<8>, RID, GenericComparator<8>> *tree, const std::vector<int64_t> &keys,
                  __attribute__((unused)) uint64_t thread_itr = 0) {
  GenericKey<8> index_key;
  RID rid;

  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree->Insert(index_key, rid);
  }
}

// helper function to seperate insert
void InsertHelperSplit(BPlusTree<GenericKey<8>, RID, GenericComparator<8>> *tree, const std::vector<int64_t> &keys,
                       int total_threads, __attribute__((unused)) uint64_t thread_itr) {
  GenericKey<8> index_key;
  RID rid;

  for (auto key : keys) {
    if (static_cast<uint64_t>(key) % total_threads == thread_itr) {
      int64_t value = key & 0xFFFFFFFF;
      rid.Set(static_cast<int32_t>(key >> 32), value);
      index_key.SetFromInteger(key);
      tree->Insert(index_key, rid);
    }
  }
}

// helper function to delete
void DeleteHelper(BPlusTree<GenericKey<8>, RID, GenericComparator<8>> *tree, const std::vector<int64_t> &remove_keys,
                  __attribute__((unused)) uint64_t thread_itr = 0) {
  GenericKey<8> index_key;

  for (auto key : remove_keys) {
    index_key.SetFromInteger(key);
    // std::cout << "Thread " << std::this_thread::get_id()<<" try reomve "<<key<<std::endl;
    tree->Remove(index_key);
    // std::cout << "Thread " << std::this_thread::get_id()<<" success reomve "<<key<<std::endl;
  }
}

// helper function to seperate delete
void DeleteHelperSplit(BPlusTree<GenericKey<8>, RID, GenericComparator<8>> *tree,
                       const std::vector<int64_t> &remove_keys, int total_threads,
                       __attribute__((unused)) uint64_t thread_itr) {
  GenericKey<8> index_key;

  for (auto key : remove_keys) {
    if (static_cast<uint64_t>(key) % total_threads == thread_itr) {
      index_key.SetFromInteger(key);
      tree->Remove(index_key);
    }
  }
}

void LookupHelper(BPlusTree<GenericKey<8>, RID, GenericComparator<8>> *tree, const std::vector<int64_t> &keys,
                  __attribute__((unused)) uint64_t thread_itr = 0) {
  GenericKey<8> index_key;
  RID rid;
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    std::vector<RID> result;
    bool res = tree->GetValue(index_key, &result);
    ASSERT_EQ(res, true);
    ASSERT_EQ(result.size(), 1);
    ASSERT_EQ(result[0], rid);
  }
}
const size_t NUM_ITERS = 50;
const size_t MIXTEST_NUM_ITERS = 20;
static const size_t BPM_SIZE = 50;

void InsertTest1Call() {
  for (size_t iter = 0; iter < NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 3, 5);

    // keys to Insert
    std::vector<int64_t> keys;
    int64_t scale_factor = 100;
    for (int64_t key = 1; key < scale_factor; key++) {
      keys.push_back(key);
    }
    LaunchParallelTest(2, InsertHelper, &tree, keys);

    std::vector<RID> rids;
    GenericKey<8> index_key;
    for (auto key : keys) {
      rids.clear();
      index_key.SetFromInteger(key);
      tree.GetValue(index_key, &rids);
      ASSERT_EQ(rids.size(), 1);

      int64_t value = key & 0xFFFFFFFF;
      ASSERT_EQ(rids[0].GetSlotNum(), value);
    }

    int64_t start_key = 1;
    int64_t current_key = start_key;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      auto location = pair.second;
      ASSERT_EQ(location.GetPageId(), 0);
      ASSERT_EQ(location.GetSlotNum(), current_key);
      current_key = current_key + 1;
    }

    ASSERT_EQ(current_key, keys.size() + 1);

    delete disk_manager;
    delete bpm;
    remove("test.db");
    remove("test.log");
  }
}

void InsertTest2Call() {
  for (size_t iter = 0; iter < NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 3, 5);

    // keys to Insert
    std::vector<int64_t> keys;
    int64_t scale_factor = 1000;
    for (int64_t key = 1; key < scale_factor; key++) {
      keys.push_back(key);
    }
    LaunchParallelTest(2, InsertHelperSplit, &tree, keys, 2);

    std::vector<RID> rids;
    GenericKey<8> index_key;
    for (auto key : keys) {
      rids.clear();
      index_key.SetFromInteger(key);
      tree.GetValue(index_key, &rids);
      ASSERT_EQ(rids.size(), 1);

      int64_t value = key & 0xFFFFFFFF;
      ASSERT_EQ(rids[0].GetSlotNum(), value);
    }

    int64_t start_key = 1;
    int64_t current_key = start_key;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      auto location = pair.second;
      ASSERT_EQ(location.GetPageId(), 0);
      ASSERT_EQ(location.GetSlotNum(), current_key);
      current_key = current_key + 1;
    }

    ASSERT_EQ(current_key, keys.size() + 1);

    delete disk_manager;
    delete bpm;
    remove("test.db");
    remove("test.log");
  }
}

void DeleteTest1Call() {
  for (size_t iter = 0; iter < NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 3, 5);

    // sequential insert
    std::vector<int64_t> keys = {1, 2, 3, 4, 5};
    InsertHelper(&tree, keys);

    std::vector<int64_t> remove_keys = {1, 5, 3, 4};
    // 开始执行删除函数
    LaunchParallelTest(2, DeleteHelper, &tree, remove_keys);

    int64_t start_key = 2;
    int64_t current_key = start_key;
    int64_t size = 0;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      auto location = pair.second;
      ASSERT_EQ(location.GetPageId(), 0);
      ASSERT_EQ(location.GetSlotNum(), current_key);
      current_key = current_key + 1;
      size = size + 1;
    }

    ASSERT_EQ(size, 1);

    delete disk_manager;
    delete bpm;
    remove("test.db");
    remove("test.log");
  }
}

void DeleteTest2Call() {
  for (size_t iter = 0; iter < NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 3, 5);

    // sequential insert
    std::vector<int64_t> keys = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    InsertHelper(&tree, keys);

    std::vector<int64_t> remove_keys = {1, 4, 3, 2, 5, 6};
    LaunchParallelTest(2, DeleteHelperSplit, &tree, remove_keys, 2);

    int64_t start_key = 7;
    int64_t current_key = start_key;
    int64_t size = 0;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      auto location = pair.second;
      ASSERT_EQ(location.GetPageId(), 0);
      ASSERT_EQ(location.GetSlotNum(), current_key);
      current_key = current_key + 1;
      size = size + 1;
    }

    ASSERT_EQ(size, 4);

    delete disk_manager;
    delete bpm;
    remove("test.db");
    remove("test.log");
  }
}

void MixTest1Call() {
  for (size_t iter = 0; iter < MIXTEST_NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 3, 5);

    // first, populate index
    std::vector<int64_t> for_insert;
    std::vector<int64_t> for_delete;
    int64_t sieve = 2;  // divide evenly
    int64_t total_keys = 1000;
    for (int64_t i = 1; i <= total_keys; i++) {
      if (i % sieve == 0) {
        for_insert.push_back(i);
      } else {
        for_delete.push_back(i);
      }
    }
    // Insert all the keys to delete
    InsertHelper(&tree, for_delete);

    auto insert_task = [&](int tid) { InsertHelper(&tree, for_insert); };
    auto delete_task = [&](int tid) { DeleteHelper(&tree, for_delete); };
    std::vector<std::function<void(int)>> tasks;
    tasks.emplace_back(insert_task);
    tasks.emplace_back(delete_task);
    std::vector<std::thread> threads;
    size_t num_threads = 10;
    for (size_t i = 0; i < num_threads; i++) {
      threads.emplace_back(tasks[i % tasks.size()], i);
    }
    for (size_t i = 0; i < num_threads; i++) {
      threads[i].join();
    }

    int64_t size = 0;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      ASSERT_EQ((pair.first).ToString(), for_insert[size]);
      size++;
    }

    ASSERT_EQ(size, for_insert.size());

    delete disk_manager;
    delete bpm;
    remove("test.db");
    remove("test.log");
  }
}

void MixTest2Call() {
  for (size_t iter = 0; iter < MIXTEST_NUM_ITERS; iter++) {
    // create KeyComparator and index schema
    auto key_schema = ParseCreateStatement("a bigint");
    GenericComparator<8> comparator(key_schema.get());

    auto *disk_manager = new DiskManagerUnlimitedMemory();
    auto *bpm = new BufferPoolManager(BPM_SIZE, disk_manager);

    // create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator);

    // Add perserved_keys
    std::vector<int64_t> perserved_keys;
    std::vector<int64_t> dynamic_keys;
    int64_t total_keys = 1000;
    int64_t sieve = 5;
    for (int64_t i = 1; i <= total_keys; i++) {
      if (i % sieve == 0) {
        perserved_keys.push_back(i);
      } else {
        dynamic_keys.push_back(i);
      }
    }
    InsertHelper(&tree, perserved_keys);

    size_t size;

    auto insert_task = [&](int tid) { InsertHelper(&tree, dynamic_keys); };
    auto delete_task = [&](int tid) { DeleteHelper(&tree, dynamic_keys); };
    auto lookup_task = [&](int tid) { LookupHelper(&tree, perserved_keys); };

    std::vector<std::thread> threads;
    std::vector<std::function<void(int)>> tasks;
    tasks.emplace_back(insert_task);
    tasks.emplace_back(delete_task);
    tasks.emplace_back(lookup_task);

    size_t num_threads = 6;
    for (size_t i = 0; i < num_threads; i++) {
      threads.emplace_back(tasks[i % tasks.size()], i);
    }
    for (size_t i = 0; i < num_threads; i++) {
      threads[i].join();
    }

    // Check all reserved keys exist
    size = 0;

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      if ((pair.first).ToString() % sieve == 0) {
        size++;
      }
    }

    ASSERT_EQ(size, perserved_keys.size());

    delete disk_manager;
    delete bpm;
  }
}

TEST(BPlusTreeTests, DISABLED_BasicInsertTest) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // allocate header_page
  page_id_t page_id = bpm->NewPage();
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 2, 3);
  GenericKey<8> index_key;
  RID rid;

  // 1. 插入单个键值对
  int64_t key = 42;
  int64_t value = key & 0xFFFFFFFF;
  rid.Set(static_cast<int32_t>(key), value);
  index_key.SetFromInteger(key);
  tree.Insert(index_key, rid);

  // 2. 获取根页面
  auto root_page_id = tree.GetRootPageId();
  auto root_page_guard = bpm->ReadPage(root_page_id);
  auto root_page = root_page_guard.As<BPlusTreePage>();

  // 3. 验证页面有效性
  ASSERT_NE(root_page, nullptr);  // ✓ 页面存在

  // 4. 验证树结构
  ASSERT_TRUE(root_page->IsLeafPage());  // ✓ 单节点树，根即叶子

  // 5. 类型转换
  auto root_as_leaf = root_page_guard.As<BPlusTreeLeafPage<GenericKey<8>, RID, GenericComparator<8>>>();

  // 6. 验证数据数量
  ASSERT_EQ(root_as_leaf->GetSize(), 1);  // ✓ 包含1个元素

  // 7. 验证数据内容
  ASSERT_EQ(comparator(root_as_leaf->KeyAt(0), index_key), 0);  // ✓ 键值正确

  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_InsertTest1NoIterator) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // allocate header_page
  page_id_t page_id = bpm->NewPage();
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 2, 3);
  GenericKey<8> index_key;
  RID rid;

  // 插入5个key
  std::vector<int64_t> keys = {1, 2, 3, 4, 5};
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid);
  }

  bool is_present;
  std::vector<RID> rids;

  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    is_present = tree.GetValue(index_key, &rids);

    EXPECT_EQ(is_present, true);
    EXPECT_EQ(rids.size(), 1);
    EXPECT_EQ(rids[0].GetPageId(), 0);
    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }
  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_InsertTest2) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // allocate header_page
  page_id_t page_id = bpm->NewPage();
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 2, 3);
  GenericKey<8> index_key;
  RID rid;

  std::vector<int64_t> keys = {5, 4, 3, 2, 1};
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid);
  }

  std::vector<RID> rids;
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    EXPECT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }

  int64_t start_key = 1;
  int64_t current_key = start_key;
  for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
    auto pair = *iter;
    auto location = pair.second;
    EXPECT_EQ(location.GetPageId(), 0);
    EXPECT_EQ(location.GetSlotNum(), current_key);
    current_key = current_key + 1;
  }

  EXPECT_EQ(current_key, keys.size() + 1);

  start_key = 3;
  current_key = start_key;
  index_key.SetFromInteger(start_key);
  for (auto iterator = tree.Begin(index_key); !iterator.IsEnd(); ++iterator) {
    auto location = (*iterator).second;
    EXPECT_EQ(location.GetPageId(), 0);
    EXPECT_EQ(location.GetSlotNum(), current_key);
    current_key = current_key + 1;
  }
  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_DeleteTestNoIterator) {
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // allocate header_page
  page_id_t page_id = bpm->NewPage();
  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 2, 3);
  GenericKey<8> index_key;
  RID rid;

  std::vector<int64_t> keys = {1, 2, 3, 4, 5};
  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid);
  }

  std::vector<RID> rids;
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    EXPECT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    EXPECT_EQ(rids[0].GetSlotNum(), value);
  }

  std::vector<int64_t> remove_keys = {1, 5, 3, 4};
  for (auto key : remove_keys) {
    index_key.SetFromInteger(key);
    tree.Remove(index_key);
  }

  int64_t size = 0;
  bool is_present;

  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    is_present = tree.GetValue(index_key, &rids);

    if (!is_present) {
      EXPECT_NE(std::find(remove_keys.begin(), remove_keys.end(), key), remove_keys.end());
    } else {
      EXPECT_EQ(rids.size(), 1);
      EXPECT_EQ(rids[0].GetPageId(), 0);
      EXPECT_EQ(rids[0].GetSlotNum(), key);
      ++size;
    }
  }
  EXPECT_EQ(size, 1);

  // Remove the remaining key
  index_key.SetFromInteger(2);
  tree.Remove(index_key);
  auto root_page_id = tree.GetRootPageId();
  ASSERT_EQ(root_page_id, INVALID_PAGE_ID);

  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_SequentialEdgeMixTest) {  // NOLINT
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // 2 没问题 直接看3
  for (int leaf_max_size = 2; leaf_max_size <= 5; leaf_max_size++) {
    // std::cout<<"leaf_max_size: "<<leaf_max_size<<std::endl;
    //  create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, leaf_max_size, 3);
    GenericKey<8> index_key;
    RID rid;

    std::vector<int64_t> keys = {1, 5, 15, 20, 25, 2, -1, -2, 6, 14, 4};
    std::vector<int64_t> inserted = {};
    std::vector<int64_t> deleted = {};
    for (auto key : keys) {
      int64_t value = key & 0xFFFFFFFF;
      rid.Set(static_cast<int32_t>(key >> 32), value);
      index_key.SetFromInteger(key);
      tree.Insert(index_key, rid);
      inserted.push_back(key);
      auto res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
      ASSERT_TRUE(res);
    }

    index_key.SetFromInteger(1);
    tree.Remove(index_key);
    deleted.push_back(1);
    inserted.erase(std::find(inserted.begin(), inserted.end(), 1));
    auto res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
    ASSERT_TRUE(res);

    index_key.SetFromInteger(3);
    rid.Set(3, 3);
    tree.Insert(index_key, rid);
    inserted.push_back(3);
    res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
    ASSERT_TRUE(res);

    keys = {4, 14, 6, 2, 15, -2, -1, 3, 5, 25, 20};
    for (auto key : keys) {
      index_key.SetFromInteger(key);
      tree.Remove(index_key);
      deleted.push_back(key);
      inserted.erase(std::find(inserted.begin(), inserted.end(), key));
      res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
      ASSERT_TRUE(res);
      // std::cout<<key<<std::endl;
    }
  }

  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_MySequentialEdgeMixTest) {  // NOLINT
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(50, disk_manager.get());
  // 2 没问题 直接看3
  for (int leaf_max_size = 2; leaf_max_size <= 5; leaf_max_size++) {
    // std::cout<<"leaf_max_size: "<<leaf_max_size<<std::endl;
    //  create and fetch header_page
    page_id_t page_id = bpm->NewPage();

    // create b+ tree
    BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, leaf_max_size, 3);
    GenericKey<8> index_key;
    RID rid;

    std::vector<int64_t> keys = {1, 5, 15, 20, 25, 2, -1, -2, 6, 14, 4};
    std::vector<int64_t> inserted = {};
    std::vector<int64_t> deleted = {};
    for (auto key : keys) {
      int64_t value = key & 0xFFFFFFFF;
      rid.Set(static_cast<int32_t>(key >> 32), value);
      index_key.SetFromInteger(key);
      tree.Insert(index_key, rid);
      inserted.push_back(key);
      auto res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
      ASSERT_TRUE(res);
    }

    index_key.SetFromInteger(1);
    tree.Remove(index_key);
    deleted.push_back(1);
    inserted.erase(std::find(inserted.begin(), inserted.end(), 1));
    auto res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
    ASSERT_TRUE(res);

    index_key.SetFromInteger(3);
    rid.Set(3, 3);
    tree.Insert(index_key, rid);
    inserted.push_back(3);
    res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
    ASSERT_TRUE(res);

    // keys = {4, 14, 6, 2, 15, -2, -1, 3, 5, 25, 20};
    keys = {4, 14, 6, 2, 15, -2, -1, 3, 5, 25};
    int64_t reverse_key = 20;
    int64_t size = 0;

    for (auto key : keys) {
      index_key.SetFromInteger(key);
      tree.Remove(index_key);
      deleted.push_back(key);
      inserted.erase(std::find(inserted.begin(), inserted.end(), key));
      res = TreeValuesMatch<GenericKey<8>, RID, GenericComparator<8>>(tree, inserted, deleted);
      ASSERT_TRUE(res);
      // std::cout<<key<<std::endl;
    }
    for (auto key : keys) {
      index_key.SetFromInteger(key);
      tree.Remove(index_key);
      // std::cout<<key<<std::endl;
    }

    for (auto iter = tree.Begin(); iter != tree.End(); ++iter) {
      const auto &pair = *iter;
      auto location = pair.second;
      ASSERT_EQ(location.GetPageId(), 0);
      ASSERT_EQ(location.GetSlotNum(), reverse_key);
      size = size + 1;
    }

    ASSERT_EQ(size, 1);
  }

  delete bpm;
}

TEST(BPlusTreeTests, DISABLED_BasicScaleTest) {  // NOLINT
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(30, disk_manager.get());

  // allocate header_page
  page_id_t page_id = bpm->NewPage();

  // create b+ tree
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm, comparator, 2, 3);
  GenericKey<8> index_key;
  RID rid;

  int64_t scale = 8000;
  std::vector<int64_t> keys(scale);
  std::iota(keys.begin(), keys.end(), 1);

  // 使用固定时间戳，或者从环境变量读取
  uint32_t seed = 12345;  // 固定种子
  // 或者: uint32_t seed = std::getenv("TEST_SEED") ? std::atoi(std::getenv("TEST_SEED")) : 42;
  auto rng = std::default_random_engine{seed};
  std::shuffle(keys.begin(), keys.end(), rng);

  for (auto key : keys) {
    int64_t value = key & 0xFFFFFFFF;
    rid.Set(static_cast<int32_t>(key >> 32), value);
    index_key.SetFromInteger(key);
    tree.Insert(index_key, rid);
  }

  std::vector<RID> rids;
  for (auto key : keys) {
    rids.clear();
    index_key.SetFromInteger(key);
    tree.GetValue(index_key, &rids);
    ASSERT_EQ(rids.size(), 1);

    int64_t value = key & 0xFFFFFFFF;
    ASSERT_EQ(rids[0].GetSlotNum(), value);
  }
  delete bpm;
}

TEST(BPlusTreeContentionTest, DISABLED_BPlusTreeContentionBenchmark) {  // NOLINT
  std::cout << "This test will see how your B+ tree performance differs with and without contention." << std::endl;
  std::cout << "If your submission timeout, segfault, or didn't implement lock crabbing, we will manually deduct all "
               "concurrent test points (maximum 25)."
            << std::endl;
  std::cout << "left_node_size = 2" << std::endl;

  std::vector<size_t> time_ms_with_mutex;
  std::vector<size_t> time_ms_wo_mutex;
  for (size_t iter = 0; iter < 20; iter++) {
    bool enable_mutex = iter % 2 == 0;
    auto clock_start = std::chrono::system_clock::now();
    ASSERT_TRUE(BPlusTreeLockBenchmarkCall(32, 2, enable_mutex));
    auto clock_end = std::chrono::system_clock::now();
    auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(clock_end - clock_start);
    if (enable_mutex) {
      time_ms_with_mutex.push_back(dur.count());
    } else {
      time_ms_wo_mutex.push_back(dur.count());
    }
  }

  std::cout << "<<< BEGIN" << std::endl;
  std::cout << "Normal Access Time: ";
  double ratio_1 = 0;
  double ratio_2 = 0;
  for (auto x : time_ms_wo_mutex) {
    std::cout << x << " ";
    ratio_1 += x;
  }
  std::cout << std::endl;

  std::cout << "Serialized Access Time: ";
  for (auto x : time_ms_with_mutex) {
    std::cout << x << " ";
    ratio_2 += x;
  }
  std::cout << std::endl;
  std::cout << "Ratio: " << ratio_1 / ratio_2 << std::endl;
  std::cout << ">>> END" << std::endl;
  std::cout << "If your above data is an outlier in all submissions (based on statistics and probably some "
               "machine-learning), TAs will manually inspect your code to ensure you are implementing lock crabbing "
               "correctly."
            << std::endl;
}

TEST(BPlusTreeContentionTest, DISABLED_BPlusTreeContentionBenchmark2) {  // NOLINT
  std::cout << "This test will see how your B+ tree performance differs with and without contention." << std::endl;
  std::cout << "If your submission timeout, segfault, or didn't implement lock crabbing, we will manually deduct all "
               "concurrent test points (maximum 25)."
            << std::endl;
  std::cout << "left_node_size = 10" << std::endl;

  std::vector<size_t> time_ms_with_mutex;
  std::vector<size_t> time_ms_wo_mutex;
  for (size_t iter = 0; iter < 20; iter++) {
    bool enable_mutex = iter % 2 == 0;
    auto clock_start = std::chrono::system_clock::now();
    ASSERT_TRUE(BPlusTreeLockBenchmarkCall(32, 10, enable_mutex));
    auto clock_end = std::chrono::system_clock::now();
    auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(clock_end - clock_start);
    if (enable_mutex) {
      time_ms_with_mutex.push_back(dur.count());
    } else {
      time_ms_wo_mutex.push_back(dur.count());
    }
  }

  std::cout << "<<< BEGIN2" << std::endl;
  std::cout << "Normal Access Time: ";
  double ratio_1 = 0;
  double ratio_2 = 0;
  for (auto x : time_ms_wo_mutex) {
    std::cout << x << " ";
    ratio_1 += x;
  }
  std::cout << std::endl;

  std::cout << "Serialized Access Time: ";
  for (auto x : time_ms_with_mutex) {
    std::cout << x << " ";
    ratio_2 += x;
  }
  std::cout << std::endl;
  std::cout << "Ratio: " << ratio_1 / ratio_2 << std::endl;
  std::cout << ">>> END2" << std::endl;
  std::cout << "If your above data is an outlier in all submissions (based on statistics and probably some "
               "machine-learning), TAs will manually inspect your code to ensure you are implementing lock crabbing "
               "correctly."
            << std::endl;
}

TEST(BPlusTreeConcurrentTest, DISABLED_DeleteTest1) {  // NOLINT
  DeleteTest1Call();
}

TEST(BPlusTreeConcurrentTest, DISABLED_InsertTest1) {  // NOLINT
  InsertTest1Call();
}

TEST(BPlusTreeConcurrentTest, DISABLED_MixTest1) {  // NOLINT
  MixTest1Call();
}

TEST(BPlusTreeConcurrentTest, DISABLED_InsertTest2) {  // NOLINT
  InsertTest2Call();
}

TEST(BPlusTreeConcurrentTest, DISABLED_DeleteTest2) {  // NOLINT
  DeleteTest2Call();
}

TEST(BPlusTreeConcurrentTest, DISABLED_MixTest2) {  // NOLINT
  MixTest2Call();
}

// 辅助函数：从list中随机选择并删除一个元素
template<typename T>
T RandomSelectAndRemove(std::list<T>& list, std::default_random_engine& rng) {
  if (list.empty()) {
    throw std::runtime_error("Cannot select from empty list");
  }
  
  std::uniform_int_distribution<size_t> select_dist(0, list.size() - 1);
  size_t select_index = select_dist(rng);
  
  auto select_it = list.begin();
  std::advance(select_it, select_index);
  T value = *select_it;
  list.erase(select_it);
  
  return value;
}

// 辅助函数：将元素插入到list的随机位置
template<typename T>
void RandomInsert(std::list<T>& list, const T& value, std::default_random_engine& rng) {
  if (list.empty()) {
    list.push_back(value);
  } else {
    std::uniform_int_distribution<size_t> pos_dist(0, list.size());
    size_t insert_pos = pos_dist(rng);
    
    auto insert_it = list.begin();
    std::advance(insert_it, insert_pos);
    list.insert(insert_it, value);
  }
}

// 辅助函数：从set中随机选择并删除一个元素
template<typename T>
T RandomSelectAndRemove(std::set<T>& set, std::default_random_engine& rng) {
  if (set.empty()) {
    throw std::runtime_error("Cannot select from empty set");
  }
  
  std::uniform_int_distribution<size_t> select_dist(0, set.size() - 1);
  size_t select_index = select_dist(rng);
  
  auto select_it = set.begin();
  std::advance(select_it, select_index);
  T value = *select_it;
  set.erase(select_it);
  
  return value;
}

// 辅助函数：将元素插入到set中（set会自动排序）
template<typename T>
void RandomInsert(std::set<T>& set, const T& value, std::default_random_engine& rng) {
  set.insert(value);  // set会自动处理位置和去重
}

void CheckIterTestFun(std::set<int64_t> &keys_set,
  std::list<int64_t> &key_in_tree,
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree){
  //std::cout << "    Verifying iterator order consistency..." << std::endl;

  auto it_keys_set = keys_set.begin();
  auto iter_tree = tree.Begin();
  int64_t compared_count = 0;
  while (it_keys_set != keys_set.end() && iter_tree != tree.End()) {
      const auto &pair = *iter_tree;
      int64_t current_key = pair.first.ToString();
      int64_t expected_key = *it_keys_set;
      
      // 验证键值一致
      ASSERT_EQ(current_key, expected_key) 
          << "Iterator key mismatch at position " << compared_count 
          << ": expected " << expected_key << ", got " << current_key;
      
      // 验证 RID 值正确
      int64_t expected_value = expected_key & 0xFFFFFFFF;
      ASSERT_EQ(pair.second.GetSlotNum(), expected_value) 
          << "Iterator RID value mismatch for key " << current_key;
      
      ++it_keys_set;
      ++iter_tree;
      ++compared_count;
  }

  // 验证两个迭代器都到达了末尾（长度一致）
  ASSERT_TRUE(it_keys_set == keys_set.end()) 
      << "Set iterator has more elements than tree iterator";
  ASSERT_TRUE(iter_tree == tree.End()) 
      << "Tree iterator has more elements than set iterator";

  // 验证总数量
  ASSERT_EQ(compared_count, keys_set.size()) 
      << "Compared count should equal set size";
  ASSERT_EQ(compared_count, key_in_tree.size()) 
      << "Compared count should equal key_in_tree size";
}

void CheckInTree(  std::list<int64_t> &key_in_tree,
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree){
  GenericKey<8> index_key;
  std::vector<RID> rids;

  for (int64_t tkey : key_in_tree) {
    rids.clear();
    index_key.SetFromInteger(tkey);
    bool found = tree.GetValue(index_key, &rids);
    ASSERT_TRUE(found) << "Key " << tkey << " should exist in tree (in key_in_tree)";
    ASSERT_EQ(rids.size(), 1) << "Key " << tkey << " should have exactly one value";
    int64_t expected_value = tkey & 0xFFFFFFFF;
    ASSERT_EQ(rids[0].GetSlotNum(), expected_value) << "Key " << tkey << " has wrong value";
  }
}

void CheckOutTree(  std::list<int64_t> &key_out_tree,
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree){
  GenericKey<8> index_key;
  std::vector<RID> rids;

  for (int64_t tkey : key_out_tree) {
    rids.clear();
    index_key.SetFromInteger(tkey);
    bool found = tree.GetValue(index_key, &rids);
    ASSERT_FALSE(found) << "Key " << tkey << " should not exist in tree (in key_out_tree)";
  }

}

void RunMyTest(std::default_random_engine& rng,
BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree,
int64_t &insert_scale_per_iter,
int64_t &del_scale_per_iter,
int64_t &scale,
int64_t &iter_nums
){
  GenericKey<8> index_key;
  RID rid;
  std::vector<RID> rids;
  int64_t mkey = 1;
  int64_t mvalue = mkey & 0xFFFFFFFF;

  // 初始化两个列表
  std::list<int64_t> key_out_tree;  // 可插入的键列表
  std::list<int64_t> key_in_tree;  // 可删除的键列表

  // 初始状态：所有键都可以插入，没有键可以删除
  // key_in_tree 初始为空
  for (int64_t tkey = 1; tkey <= scale; tkey++) {
    key_out_tree.push_back(tkey);
  }

  // 验证B树中应该有的元素
  std::set<int64_t> keys_set;

  for (int64_t iter = 0; iter < iter_nums; iter++) {

    // === 插入阶段 ===
    if (!key_out_tree.empty()) {
      // 计算实际要插入的数量
      int64_t to_insert = std::min(insert_scale_per_iter, static_cast<int64_t>(key_out_tree.size()));
      
      // 插入
      for (int64_t i = 0; i < to_insert; i++) {
        // 从 key_out_tree 中随机选择并删除一个键
        mkey = RandomSelectAndRemove(key_out_tree, rng);
        // 插入到 B+ 树
        mvalue = mkey & 0xFFFFFFFF;
        rid.Set(static_cast<int32_t>(mkey >> 32), mvalue);
        index_key.SetFromInteger(mkey);
        tree.Insert(index_key, rid);
        // 将键添加到 key_in_tree 的随机位置
        RandomInsert(key_in_tree, mkey, rng);
        // 插入
        keys_set.insert(mkey);
        // 验证
        CheckIterTestFun(keys_set, key_in_tree,tree);
      }
      
      // 插入了的 应该在树中
      CheckInTree(key_in_tree, tree);

      // 验证 key_out_tree 中的所有键都不在树中
      CheckOutTree(key_out_tree, tree);

      // 验证两个列表的总大小等于 scale
      ASSERT_EQ(key_out_tree.size() + key_in_tree.size(), scale) 
      << "Total keys in both lists should equal scale";

      // 迭代器验证：比较 B+ 树迭代器顺序与 set 顺序
      CheckIterTestFun(keys_set, key_in_tree, tree);    
    }
    
    // === 删除阶段 ===
    if (!key_in_tree.empty()) {
      // 计算实际要删除的数量
      int64_t to_delete = std::min(del_scale_per_iter, static_cast<int64_t>(key_in_tree.size()));
      
      // 删除
      for (int64_t i = 0; i < to_delete; i++) {
        // 从 key_in_tree 中随机选择并删除一个键
        mkey = RandomSelectAndRemove(key_in_tree, rng);
        // 从 B+ 树删除
        index_key.SetFromInteger(mkey);
        tree.Remove(index_key);
        keys_set.erase(mkey);
        // 将键添加到 key_out_tree 的随机位置
        RandomInsert(key_out_tree, mkey, rng);
        // 此处有bug
        CheckIterTestFun(keys_set, key_in_tree, tree);
      }

      // 插入了的 应该在树中
      CheckInTree(key_in_tree,tree);

      // 验证 key_out_tree 中的所有键都不在树中
      CheckOutTree(key_out_tree,tree);

      // 验证两个列表的总大小等于 scale
      ASSERT_EQ(key_out_tree.size() + key_in_tree.size(), scale) 
      << "Total keys in both lists should equal scale";

      // 迭代器验证：比较 B+ 树迭代器顺序与 set 顺序
      CheckIterTestFun(keys_set, key_in_tree , tree);
    }
    
  }
}

void CheckIterTestFunOrder(std::list<int64_t> &key_in_tree,
  BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree){
  //std::cout << "    Verifying iterator order consistency..." << std::endl;

  auto it_keys_list = key_in_tree.begin();
  auto iter_tree = tree.Begin();
  int64_t compared_count = 0;
  while (it_keys_list != key_in_tree.end() && iter_tree != tree.End()) {
      const auto &pair = *iter_tree;
      int64_t current_key = pair.first.ToString();
      int64_t expected_key = *it_keys_list;
      
      // 验证键值一致
      ASSERT_EQ(current_key, expected_key) 
          << "Iterator key mismatch at position " << compared_count 
          << ": expected " << expected_key << ", got " << current_key;
      
      // 验证 RID 值正确
      int64_t expected_value = expected_key & 0xFFFFFFFF;
      ASSERT_EQ(pair.second.GetSlotNum(), expected_value) 
          << "Iterator RID value mismatch for key " << current_key;
      
      ++it_keys_list;
      ++iter_tree;
      ++compared_count;
  }

  // 验证两个迭代器都到达了末尾（长度一致）
  ASSERT_TRUE(it_keys_list == key_in_tree.end()) 
      << "Set iterator has more elements than tree iterator";
  ASSERT_TRUE(iter_tree == tree.End()) 
      << "Tree iterator has more elements than set iterator";

  // 验证总数量
  ASSERT_EQ(compared_count, key_in_tree.size()) 
      << "Compared count should equal key_in_tree size";
}

void RunMyTestOrder(std::default_random_engine& rng,
BPlusTree<GenericKey<8>, RID, GenericComparator<8>> &tree,
int64_t &insert_scale_per_iter,
int64_t &del_scale_per_iter,
int64_t &scale,
int64_t &iter_nums
){
  GenericKey<8> index_key;
  RID rid;
  std::vector<RID> rids;
  int64_t mkey = 1;
  int64_t mvalue = mkey & 0xFFFFFFFF;

  // 初始化两个列表
  std::list<int64_t> key_out_tree;  // 可插入的键列表
  std::list<int64_t> key_in_tree;  // 可删除的键列表

  // 初始状态：所有键都可以插入，没有键可以删除
  // key_in_tree 初始为空
  for (int64_t tkey = 1; tkey <= scale; tkey++) {
    key_out_tree.push_back(tkey);
  }

  for (int64_t iter = 0; iter < iter_nums; iter++) {

    // === 插入阶段 ===
    if (!key_out_tree.empty()) {
      // 计算实际要插入的数量
      int64_t to_insert = std::min(insert_scale_per_iter, static_cast<int64_t>(key_out_tree.size()));
      
      // 插入
      for (int64_t i = 0; i < to_insert; i++) {
        // 从 key_out_tree 中随机选择并删除一个键
        mkey = key_out_tree.back();
        key_out_tree.pop_back();
        // 插入到 B+ 树
        mvalue = mkey & 0xFFFFFFFF;
        rid.Set(static_cast<int32_t>(mkey >> 32), mvalue);
        index_key.SetFromInteger(mkey);
        tree.Insert(index_key, rid);
        // 将键添加到 key_in_tree 的随机位置
        key_in_tree.push_front(mkey);
        // 验证
        CheckIterTestFunOrder(key_in_tree,tree);
      }
      
      // 插入了的 应该在树中
      CheckInTree(key_in_tree, tree);

      // 验证 key_out_tree 中的所有键都不在树中
      CheckOutTree(key_out_tree, tree);

      // 验证两个列表的总大小等于 scale
      ASSERT_EQ(key_out_tree.size() + key_in_tree.size(), scale) 
      << "Total keys in both lists should equal scale";

      // 迭代器验证：比较 B+ 树迭代器顺序与 set 顺序
      CheckIterTestFunOrder(key_in_tree, tree);    
    }
    
    // === 删除阶段 ===
    if (!key_in_tree.empty()) {
      // 计算实际要删除的数量
      int64_t to_delete = std::min(del_scale_per_iter, static_cast<int64_t>(key_in_tree.size()));
      
      // 删除
      for (int64_t i = 0; i < to_delete; i++) {
        // 从 key_in_tree 中随机选择并删除一个键
        mkey = key_in_tree.front();
        key_in_tree.pop_front();
        // 从 B+ 树删除
        index_key.SetFromInteger(mkey);
        tree.Remove(index_key);
        // 将键添加到 key_out_tree 的随机位置
        key_out_tree.push_back(mkey);
        // 此处有bug
        CheckIterTestFunOrder( key_in_tree, tree);
      }

      // 插入了的 应该在树中
      CheckInTree(key_in_tree,tree);

      // 验证 key_out_tree 中的所有键都不在树中
      CheckOutTree(key_out_tree,tree);

      // 验证两个列表的总大小等于 scale
      ASSERT_EQ(key_out_tree.size() + key_in_tree.size(), scale) 
      << "Total keys in both lists should equal scale";

      // 迭代器验证：比较 B+ 树迭代器顺序与 set 顺序
      CheckIterTestFunOrder(key_in_tree , tree);
    }
    
  }
}

TEST(BPlusTreeTests, DISABLED_MyMixScaleTest0) {  // NOLINT
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(30, disk_manager.get());

  // 测试参数
  constexpr int64_t unit = 100;                       // 单位
  constexpr int64_t ins_cof = 1;    
  constexpr int64_t del_cof = 1;                   
  
  int64_t iter_nums = 1;                    // 每个配置的迭代次数
  int64_t insert_scale_per_iter = ins_cof*unit;   // 每次迭代尝试插入的键数量
  int64_t del_scale_per_iter = del_cof*unit;      // 每次迭代尝试删除的键数量
  int64_t scale = (ins_cof+del_cof)*iter_nums*unit;   // 键值范围：1-inf

  // 使用固定种子保证可复现
  uint32_t seed = 12345;
  auto rng = std::default_random_engine{seed};

  for (int leaf_max_size = 2; leaf_max_size <= 5; leaf_max_size++) {
    for (int internal_max_size = 3; internal_max_size <= 5; internal_max_size++) {
      std::cout << "Testing leaf_max_size=" << leaf_max_size 
            << ", internal_max_size=" << internal_max_size << std::endl;
      // allocate header_page
      page_id_t page_id = bpm->NewPage();
      BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm,
                                                            comparator, leaf_max_size, internal_max_size);
      RunMyTestOrder(rng,tree,insert_scale_per_iter,
        del_scale_per_iter,scale,iter_nums);

    }
  }

  delete bpm;
}


TEST(BPlusTreeTests, MyMixScaleTest1) {  // NOLINT
  // create KeyComparator and index schema
  auto key_schema = ParseCreateStatement("a bigint");
  GenericComparator<8> comparator(key_schema.get());

  auto disk_manager = std::make_unique<DiskManagerUnlimitedMemory>();
  auto *bpm = new BufferPoolManager(30, disk_manager.get());

  // 测试参数
  constexpr int64_t unit = 100;                       // 单位
  constexpr int64_t ins_cof = 1;    
  constexpr int64_t del_cof = 1;                   
  
  int64_t iter_nums = 1;                    // 每个配置的迭代次数
  int64_t insert_scale_per_iter = ins_cof*unit;   // 每次迭代尝试插入的键数量
  int64_t del_scale_per_iter = del_cof*unit;      // 每次迭代尝试删除的键数量
  int64_t scale = (ins_cof+del_cof)*iter_nums*unit;   // 键值范围：1-inf

  // 使用固定种子保证可复现
  uint32_t seed = 12345;
  auto rng = std::default_random_engine{seed};

  for (int leaf_max_size = 2; leaf_max_size <= 2; leaf_max_size++) {
    for (int internal_max_size = 3; internal_max_size <= 3; internal_max_size++) {
      std::cout << "Testing leaf_max_size=" << leaf_max_size 
            << ", internal_max_size=" << internal_max_size << std::endl;
      // allocate header_page
      page_id_t page_id = bpm->NewPage();
      BPlusTree<GenericKey<8>, RID, GenericComparator<8>> tree("foo_pk", page_id, bpm,
                                                            comparator, leaf_max_size, internal_max_size);
      RunMyTest(rng,tree,insert_scale_per_iter,
        del_scale_per_iter,scale,iter_nums);

    }
  }

  delete bpm;
}

}  // namespace bustub
