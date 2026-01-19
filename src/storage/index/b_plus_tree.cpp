#include "storage/index/b_plus_tree.h"
#include <optional>
#include <ostream>
#include <utility>
#include <vector>
#include "common/config.h"
#include "storage/index/b_plus_tree_debug.h"
#include "storage/page/b_plus_tree_header_page.h"
#include "storage/page/b_plus_tree_page.h"
#include "storage/page/page_guard.h"

namespace bustub {

INDEX_TEMPLATE_ARGUMENTS
BPLUSTREE_TYPE::BPlusTree(std::string name, page_id_t header_page_id, BufferPoolManager *buffer_pool_manager,
                          const KeyComparator &comparator, int leaf_max_size, int internal_max_size)
    : index_name_(std::move(name)),
      bpm_(buffer_pool_manager),
      comparator_(std::move(comparator)),
      leaf_max_size_(leaf_max_size),
      internal_max_size_(internal_max_size),
      header_page_id_(header_page_id) {
  WritePageGuard guard = bpm_->WritePage(header_page_id_);
  auto root_page = guard.AsMut<BPlusTreeHeaderPage>();
  root_page->root_page_id_ = INVALID_PAGE_ID;
  // leaf_max_size_ = (leaf_max_size_+1)/2*2;
  // internal_max_size_ = (internal_max_size_+1)/2*2;
}

/*
 * Helper function to decide whether current b+tree is empty
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IsEmpty() const -> bool {
  ReadPageGuard guard = bpm_->ReadPage(header_page_id_);
  auto root_page = guard.As<BPlusTreeHeaderPage>();
  return root_page->root_page_id_ == INVALID_PAGE_ID;
}

/*****************************************************************************
 * SEARCH
 *****************************************************************************/
/*
 * Return the only value that associated with input key
 * This method is used for point query
 * @return : true means key exists
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result) -> bool {
  Context ctx;
  const LeafPage *tree_le_page = nullptr;

  FindLeafReadOptimistic(ctx, tree_le_page, key);
  // 如果树是空的
  if ( ctx.root_page_id_ == INVALID_PAGE_ID || tree_le_page == nullptr) {
    return false;
  }

  int idx;
  idx = BplusPageKeyBinarySearch(tree_le_page, key);

  if ((idx >= 0) && (comparator_(tree_le_page->KeyAt(idx), key) == 0)) {
    result->push_back(tree_le_page->ValueAt(idx));
    return true;
  }

  return false;
}

/*****************************************************************************
 * INSERTION
 *****************************************************************************/
/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: since we only support unique key, if user try to insert duplicate
 * keys return false, otherwise return true.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value) -> bool {
  InsertStatus ir = InsertEmptyTree(key, value);
  // 成功插入空树
  if (ir == InsertStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " insert " << key<<"  in Empty Tree" << std::endl;
    return true;
  }

  // 乐观锁插入成功
  ir = InsertOptimistic(key, value);
  if (ir == InsertStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " insert " << key<<"  Optimistically" << std::endl;
    return true;
  }

  // 乐观锁失败 有重复Key
  if (ir == InsertStatus::DUPLICATE_KEY) {
    return false;
  }

  // 悲观锁插入
  ir = InsertPessimistic(key, value);
  /*
  if (ir == InsertStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " insert " << key<<"  Pessimistically" << std::endl;
    return true;
  }
  return false;
  */
  return static_cast<bool>(ir == InsertStatus::SUCCESS);
}

/*****************************************************************************
 * REMOVE
 *****************************************************************************/
/*
 * Delete key & value pair associated with input key
 * If current tree is empty, return immediately.
 * If not, User needs to first find the right leaf page as deletion target, then
 * delete entry from leaf page. Remember to deal with redistribute or merge if
 * necessary.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Remove(const KeyType &key) {
  // 能不能直接把整个树给删除
  DeleteStatus ds = DeleteRooTLeaf(key);
  if (ds == DeleteStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " reomve " << key<<" In Root Leaf" << std::endl;
    return;
  }
  if (ds == DeleteStatus::UNEXIST_KEY) {
    return;
  }

  // 乐观锁删除
  ds = DeleteOptimistic(key);
  // 删除成功 或者 删除的是不存在的key 都返回
  if (ds == DeleteStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " reomve " << key<<"  Optimistically" << std::endl;
    return;
  }
  if (ds == DeleteStatus::UNEXIST_KEY) {
    return;
  }

  // 悲观锁删除
  ds = DeletePessimistic(key);
  if (ds == DeleteStatus::SUCCESS) {
    // std::cout << "Thread " << std::this_thread::get_id() << " reomve " << key<<"  Pessimistically" << std::endl;
    return;
  }
}

/*****************************************************************************
 * INDEX ITERATOR
 *****************************************************************************/
/*
 * Input parameter is void, find the leftmost leaf page first, then construct
 * index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE {
  Context ctx;
  // header page 上 读锁
  auto header_page = std::make_optional(bpm_->ReadPage(header_page_id_));
  
  // 取 root 页面 id
  ctx.root_page_id_ = header_page->As<BPlusTreeHeaderPage>()->root_page_id_;
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE(bpm_, INVALID_PAGE_ID, -1);
  }

  // 相关常量定义
  const BPlusTreePage *tree_page = nullptr;
  const InternalPage *tree_in_page = nullptr;
  page_id_t page_id = ctx.root_page_id_;

  // 根页面加读锁
  ctx.read_set_.push_back(bpm_->ReadPage(page_id));
  tree_page = ctx.read_set_.back().As<BPlusTreePage>();
  // header page 去读锁
  header_page = std::nullopt;

  // 搜索叶节点
  while (!tree_page->IsLeafPage()) {
    tree_in_page = static_cast<const InternalPage *>(tree_page);
    // 取child节点页面id
    page_id = tree_in_page->ValueAt(0);
    // 给child节点加读锁
    ctx.read_set_.push_back(bpm_->ReadPage(page_id));
    tree_page = ctx.read_set_.back().As<BPlusTreePage>();
    // 父节点去读锁
    ctx.read_set_.pop_front();
  }
  return INDEXITERATOR_TYPE(bpm_, page_id, 0);
}

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  Context ctx;
  const LeafPage *tree_le_page = nullptr;

  FindLeafReadOptimistic(ctx, tree_le_page, key);

  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE(bpm_, INVALID_PAGE_ID, -1);
  }

  int idx;
  idx = BplusPageKeyBinarySearch(tree_le_page, key);

  if ((idx >= 0) && (comparator_(tree_le_page->KeyAt(idx), key) == 0)) {
    page_id_t page_id = ctx.read_set_.back().GetPageId();
    return INDEXITERATOR_TYPE(bpm_, page_id, idx);
  }
  return INDEXITERATOR_TYPE(bpm_, INVALID_PAGE_ID, -1);
}

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(bpm_, INVALID_PAGE_ID, -1); }

/**return INDEXITERATOR_TYPE(bpm_, INVALID_PAGE_ID, -1);
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t {
  ReadPageGuard guard = bpm_->ReadPage(header_page_id_);
  auto root_page = guard.As<BPlusTreeHeaderPage>();
  return root_page->root_page_id_;
}

/*****************************************************************************
 * 叶节点查找辅助函数
 *****************************************************************************/
// 乐观查找
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::FindLeafReadOptimistic(Context &ctx, const LeafPage *&L, const KeyType &key) {
  // header page 上 读锁
  auto header_page = std::make_optional(bpm_->ReadPage(header_page_id_));
  // 取 root 页面 id
  ctx.root_page_id_ = header_page->As<BPlusTreeHeaderPage>()->root_page_id_;
  // 如果树是空的 直接返回
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return;
  }
  // 相关常量定义
  int idx = -1;
  const BPlusTreePage *tree_page = nullptr;
  const InternalPage *tree_in_page = nullptr;
  page_id_t page_id = ctx.root_page_id_;

  // 根页面加读锁
  ctx.read_set_.push_back(bpm_->ReadPage(page_id));
  tree_page = ctx.read_set_.back().As<BPlusTreePage>();
  // header page 去写锁
  header_page = std::nullopt;

  // 搜索叶节点
  while (!tree_page->IsLeafPage()) {
    tree_in_page = static_cast<const InternalPage *>(tree_page);
    // k[idx] <= key < k[idx+1] , 内部节点范围 [1,m];
    idx = BplusPageKeyBinarySearch(tree_in_page, key);
    // 取child节点页面id
    page_id = tree_in_page->ValueAt(idx);
    // 给child节点加读锁
    ctx.read_set_.push_back(bpm_->ReadPage(page_id));
    tree_page = ctx.read_set_.back().As<BPlusTreePage>();
    // 父节点去读锁
    ctx.read_set_.pop_front();
  }
  L = static_cast<const LeafPage *>(tree_page);
}

// 乐观查找
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::FindLeafOptimistic(Context &ctx, LeafPage *&L, const KeyType &key) {
  // header page 上 读锁
  auto header_page = std::make_optional(bpm_->ReadPage(header_page_id_));

  // 取 root 页面 id
  ctx.root_page_id_ = header_page->As<BPlusTreeHeaderPage>()->root_page_id_;

  // 如果树是空的 直接返回
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return;
  }

  // 相关常量定义
  int idx = -1;
  const BPlusTreePage *tree_page = nullptr;
  const InternalPage *tree_in_page = nullptr;
  LeafPage *tree_le_page = nullptr;
  page_id_t page_id = ctx.root_page_id_;

  // 根页面加读锁
  ctx.read_set_.push_back(bpm_->ReadPage(page_id));
  tree_page = ctx.read_set_.back().As<BPlusTreePage>();
  // 若为叶节点 在父节点加读锁的情况下 升级为写锁
  if (tree_page->IsLeafPage()) {
    ctx.read_set_.pop_back();
    ctx.write_set_.push_back(bpm_->WritePage(page_id));
    tree_page = ctx.write_set_.back().As<BPlusTreePage>();
    tree_le_page = ctx.write_set_.back().AsMut<LeafPage>();
  }
  // header page 去写锁
  header_page = std::nullopt;

  // 搜索叶节点
  while (!tree_page->IsLeafPage()) {
    tree_in_page = static_cast<const InternalPage *>(tree_page);
    // k[idx] <= key < k[idx+1] , 内部节点范围 [1,m];
    idx = BplusPageKeyBinarySearch(tree_in_page, key);
    // 取child节点页面id
    page_id = tree_in_page->ValueAt(idx);
    // 给child节点加读锁
    ctx.read_set_.push_back(bpm_->ReadPage(page_id));
    tree_page = ctx.read_set_.back().As<BPlusTreePage>();
    // 若为叶节点 在父节点加读锁的情况下 升级为写锁
    if (tree_page->IsLeafPage()) {
      ctx.read_set_.pop_back();
      ctx.write_set_.push_back(bpm_->WritePage(page_id));
      tree_page = ctx.write_set_.back().As<BPlusTreePage>();
      tree_le_page = ctx.write_set_.back().AsMut<LeafPage>();
    }
    // 父节点去读锁
    ctx.read_set_.pop_front();
  }

  L = tree_le_page;
}

// 悲观查找
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::FindLeafPessimistic(Context &ctx, LeafPage *&L, const KeyType &key, const SafeCheckFn &is_safe,
                                         const SafeCheckFn &root_is_safe) {
  // header page 上 写锁
  ctx.header_page_ = std::make_optional(bpm_->WritePage(header_page_id_));
  // 取 root 页面 id
  ctx.root_page_id_ = ctx.header_page_->AsMut<BPlusTreeHeaderPage>()->root_page_id_;

  // 如果树是空的 直接返回
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return;
  }

  // 相关常量定义
  int idx = -1;
  BPlusTreePage *tree_page = nullptr;
  InternalPage *tree_in_page = nullptr;
  LeafPage *tree_le_page = nullptr;
  page_id_t page_id = ctx.root_page_id_;

  // 根页面加写锁
  ctx.write_set_.push_back(bpm_->WritePage(page_id));
  tree_page = ctx.write_set_.back().AsMut<BPlusTreePage>();
  // ctx.wdeq_page_id_.push_back(page_id);

  // 根页面没有删除的可能 header_page 去写锁
  if (root_is_safe(tree_page)) {
    ctx.header_page_ = std::nullopt;
  }
  // 根页面 为叶节点
  if (tree_page->IsLeafPage()) {
    tree_le_page = static_cast<LeafPage *>(tree_page);
  }
  // 寻找叶节点
  while (!tree_page->IsLeafPage()) {
    // 转内节点
    tree_in_page = static_cast<InternalPage *>(tree_page);
    // 找页面id
    // k[idx] <= key < k[idx+1]
    idx = BplusPageKeyBinarySearch(tree_in_page, key);
    page_id = tree_in_page->ValueAt(idx);
    // 给新页 加写锁
    ctx.write_set_.push_back(bpm_->WritePage(page_id));
    // ctx.wdeq_page_id_.push_back(page_id);
    //  取新页
    tree_page = ctx.write_set_.back().AsMut<BPlusTreePage>();
    if (tree_page->IsLeafPage()) {
      tree_le_page = static_cast<LeafPage *>(tree_page);
    }
    // 新页是安全的
    if (is_safe(tree_page)) {
      while (ctx.write_set_.size() > 1) {
        ctx.write_set_.pop_front();
        // ctx.wdeq_page_id_.pop_front();
      }
      if (ctx.header_page_.has_value()) {
        ctx.header_page_ = std::nullopt;
      }
    }
  }

  L = tree_le_page;
}

/*****************************************************************************
 * 树节点内部查找辅助函数
 *****************************************************************************/
/*
 *  返回l , k[l] <= key , k[l+1] > key
 *  叶节点:最后返回的是-1 说明key比所有值都小
 *  叶节点:最后返回的是n-1 说明key比所有值都大
 *  内节点:最后返回的是0 说明key比所有值都小
 *  内节点:最后返回的是n-1 说明key比所有值都大
 *  [ key_array_[0] , key_array_[1] )
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::BplusPageKeyBinarySearch(const BPlusTreePage *page, const KeyType &key) -> int {
  int l = 0;
  int r = 0;
  int m = 0;
  if (page->IsLeafPage()) {
    auto page_leaf = static_cast<const LeafPage *>(page);
    l = -1;
    r = page_leaf->GetSize();
    while ((l + 1) < r) {
      m = l + (r - l) / 2;
      // 保证左边始终 <=
      if (comparator_(page_leaf->KeyAt(m), key) <= 0) {
        l = m;
      } else {
        r = m;
      }
    }
  } else {
    auto page_internal = static_cast<const InternalPage *>(page);
    l = 0;
    r = page_internal->GetSize() + 1;
    while ((l + 1) < r) {
      m = l + (r - l) / 2;
      // 保证左边始终 <=
      if (comparator_(page_internal->KeyAt(m), key) <= 0) {
        l = m;
      } else {
        r = m;
      }
    }
  }

  return l;
}

/*****************************************************************************
 * 插入辅助函数
 *****************************************************************************/
// 插入空树 B树高度是1的情况下 只有叶节点 没有内部节点
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertEmptyTree(const KeyType &key, const ValueType &value) -> InsertStatus {
  // header_page 写锁 , 因为是空树 必修改
  WritePageGuard header_guard = bpm_->WritePage(header_page_id_);
  auto header_page = header_guard.AsMut<BPlusTreeHeaderPage>();

  if (header_page->root_page_id_ == INVALID_PAGE_ID) {
    // 创建root节点 初始化
    page_id_t page_id = bpm_->NewPage();
    auto w_guard = bpm_->WritePage(page_id);
    auto *leaf_page = w_guard.AsMut<LeafPage>();
    leaf_page->Init(leaf_max_size_);
    // 要随时记得修改结点的size_值
    leaf_page->SetSize(1);
    // 设置root节点值
    leaf_page->SetKeyAt(0, key);
    leaf_page->SetValueAt(0, value);
    leaf_page->SetNextPageId(INVALID_PAGE_ID);
    // 修改 header_page 里面的 root_page_id
    header_page->root_page_id_ = page_id;
    return InsertStatus::SUCCESS;
  }

  return InsertStatus::FALSE;
}

// 叶节点插入值
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertInLeaf(LeafPage *tree_le_page, const KeyType &key, const ValueType &value) -> InsertStatus {
  int m = tree_le_page->GetSize();
  // 如果已经满
  if (m == tree_le_page->GetMaxSize()) {
    return InsertStatus::TREE_FULL;
  }

  int r = m - 1;
  // L.key[l] <= key < L.key[l+1] 或者 key < L.key[0]
  int l = BplusPageKeyBinarySearch(tree_le_page, key);

  // 若 l<0 key 一定不存在
  // 这个key 已经存在了 插入失败 ,
  if ((l >= 0) && (comparator_(tree_le_page->KeyAt(l), key) == 0)) {
    return InsertStatus::DUPLICATE_KEY;
  }

  // 说明 L.key[l] < key < L.key[l+1] 或者 key < L.key[l+1] , l==-1
  // 说明应该插入的位置是 l+1
  l++;

  // 设置叶节点大小
  tree_le_page->SetSize(m + 1);

  // l的值 要移到 l+1处
  for (int i = r; i >= l; i--) {
    tree_le_page->SetKeyAt(i + 1, tree_le_page->KeyAt(i));
    tree_le_page->SetValueAt(i + 1, tree_le_page->ValueAt(i));
  }

  tree_le_page->SetKeyAt(l, key);
  tree_le_page->SetValueAt(l, value);

  return InsertStatus::SUCCESS;
}

// 乐观锁 默认插入过程中不会改变结构
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertOptimistic(const KeyType &key, const ValueType &value) -> InsertStatus {
  Context ctx;
  LeafPage *tree_le_page = nullptr;

  FindLeafOptimistic(ctx, tree_le_page, key);

  return InsertInLeaf(tree_le_page, key, value);
}

// 悲观锁
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertPessimistic(const KeyType &key, const ValueType &value) -> InsertStatus {
  Context ctx;
  LeafPage *tree_le_page = nullptr;
  int idx = -1;
  // 以悲观锁方式找到叶节点
  // Insert函数中，root结点最大值为maxSize
  FindLeafPessimistic(
      ctx, tree_le_page, key, [](const BPlusTreePage *page) { return page->GetSize() < page->GetMaxSize(); },
      [](const BPlusTreePage *page) { return page->GetSize() < page->GetMaxSize(); });

  // 叶节点未满 直接插入
  if (tree_le_page->GetSize() < tree_le_page->GetMaxSize()) {
    return InsertInLeaf(tree_le_page, key, value);
  }

  // k[ idx ] <= key < k[ idx+1 ]
  idx = BplusPageKeyBinarySearch(tree_le_page, key);
  if ((idx >= 0) && comparator_(tree_le_page->KeyAt(idx), key) == 0) {
    return InsertStatus::DUPLICATE_KEY;
  }

  // k[ idx ] < key < k[ idx+1 ]
  // 应该插入的位置是 idx+1
  idx++;

  // Split叶节点
  SplitResult res = SplitLeafPage(ctx, tree_le_page, idx, key, value);
  // page_id_t p1 = res.left_.value_;
  KeyType k2 = res.key_;
  page_id_t p2 = res.value_;

  // 插入父节点
  while (!ctx.write_set_.empty()) {
    InsertStatus ir = InsertInParent(ctx, k2, p2);
    // 需要分裂
    if (ir == InsertStatus::TREE_FULL) {
      res = SplitInternalPage(ctx, k2, p2);
      // p1 = res.left_.value_;
      k2 = res.key_;
      p2 = res.value_;
    }
  }
  return InsertStatus::SUCCESS;
}

// 分裂叶节点 idx为应该插入的位置
// 如0:1 1:2 2:5 插入 3 插入位置是2
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::SplitLeafPage(Context &ctx, LeafPage *tree_le_page1, const int &idx, const KeyType &key,
                                   const ValueType &value) -> SplitResult {
  // 输入叶面的id
  page_id_t page_id1 = ctx.write_set_.back().GetPageId();
  // 计算叶面大小
  int m = tree_le_page1->GetMaxSize();
  int hm = (m + 1) / 2;
  // 创建新叶面 大小为 m-hm+1 , 旧叶面大小变为hm
  LeafPage *tree_le_page2 = nullptr;
  page_id_t page_id2 = bpm_->NewPage();
  ctx.write_set_.push_back(bpm_->WritePage(page_id2));
  tree_le_page2 = ctx.write_set_.back().AsMut<LeafPage>();
  // 创建后记得初始化
  tree_le_page2->Init(leaf_max_size_);
  tree_le_page2->SetSize(m + 1 - hm);
  // 修改next_pid
  tree_le_page2->SetNextPageId(tree_le_page1->GetNextPageId());
  tree_le_page1->SetNextPageId(page_id2);

  // 创建临时变量拷贝
  {
    std::vector<KeyType> kv;
    std::vector<ValueType> vv;
    kv.reserve(m + 1);
    vv.reserve(m + 1);

    for (int i = 0; i <= m; i++) {
      if (i < idx) {
        kv.push_back(tree_le_page1->KeyAt(i));
        vv.push_back(tree_le_page1->ValueAt(i));
      } else if (i > idx) {
        kv.push_back(tree_le_page1->KeyAt(i - 1));
        vv.push_back(tree_le_page1->ValueAt(i - 1));
      } else {
        kv.push_back(key);
        vv.push_back(value);
      }
    }

    for (int i = 0; i <= m; i++) {
      if (i < hm) {
        tree_le_page1->SetKeyAt(i, kv[i]);
        tree_le_page1->SetValueAt(i, vv[i]);
      } else {
        tree_le_page2->SetKeyAt(i - hm, kv[i]);
        tree_le_page2->SetValueAt(i - hm, vv[i]);
      }
    }
  }
  // 原页面也要修改大小
  tree_le_page1->SetSize(hm);

  // KeyType k1 =  tree_le_page1->KeyAt(0);
  KeyType k2 = tree_le_page2->KeyAt(0);

  // std::cout<<"key: "<<k1 <<" page id: "<<page_id1 <<" size: "<<tree_le_page1->GetSize()<<std::endl;
  // std::cout<<"key: "<<k2 <<" page id: "<<page_id2 <<" size: "<<tree_le_page2->GetSize()<<std::endl;

  ctx.write_set_.pop_back();
  ctx.write_set_.pop_back();

  // 如果叶节点是根
  if ((ctx.IsRootPage(page_id1)) && (ctx.write_set_.empty())) {
    page_id_t page_id = bpm_->NewPage();
    InternalPage *tree_in_page = nullptr;
    // 根页面 加写锁
    ctx.write_set_.push_back(bpm_->WritePage(page_id));
    tree_in_page = ctx.write_set_.back().AsMut<InternalPage>();
    // 初始化 有几个key 大小是多少
    tree_in_page->Init(internal_max_size_);
    tree_in_page->SetSize(1);
    // 设置值 key 0 非法 但 value 1 合法
    // tree_in_page->SetKeyAt(0, k1);
    tree_in_page->SetKeyAt(1, k2);
    tree_in_page->SetValueAt(0, page_id1);
    tree_in_page->SetValueAt(1, page_id2);
    // 更新 header_page 里面的 根节点id
    auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
    header_page->root_page_id_ = page_id;
    // std::cout<<"new root- key: "<<k2 <<" page id: "<<page_id <<" size: 1"<<std::endl;
    //  根页面 去写锁
    ctx.write_set_.pop_back();
    // 更新 header_page 解锁
    ctx.header_page_ = std::nullopt;
  }

  return {k2, page_id2};
}

// 父(内)节点插入值 value0 < key <= value
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertInParent(Context &ctx, const KeyType &key, const page_id_t &value) -> InsertStatus {
  // page_id_t page_id = ctx.write_set_.back().GetPageId();
  auto *tree_in_page = ctx.write_set_.back().AsMut<InternalPage>();

  int m = tree_in_page->GetSize();
  // 如果已经满
  if (m == tree_in_page->GetMaxSize()) {
    return InsertStatus::TREE_FULL;
  }
  int r = m;  // 内点 范围是 [1,m] 右边界是m
  // 这里不应该存在相等，假如有相等说明重复插入，乐观锁应该返回失败
  int l = BplusPageKeyBinarySearch(tree_in_page, key);
  // 说明 L.key[l] < key < L.key[l+1] 或者 key < L.key[l+1] , l==0
  // 说明应该插入的位置是 l+1
  l++;
  // 设置叶节点大小
  tree_in_page->SetSize(m + 1);

  // l的值 要移到 l+1处
  for (int i = r; i >= l; i--) {
    tree_in_page->SetKeyAt(i + 1, tree_in_page->KeyAt(i));
    tree_in_page->SetValueAt(i + 1, tree_in_page->ValueAt(i));
  }

  tree_in_page->SetKeyAt(l, key);
  tree_in_page->SetValueAt(l, value);
  /*
  if( l == 1){
    tree_in_page->SetValueAt(0, value0);
  }
  */
  ctx.write_set_.pop_back();

  return InsertStatus::SUCCESS;
}

// 分裂内节点
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::SplitInternalPage(Context &ctx, const KeyType &key, const page_id_t &value) -> SplitResult {
  page_id_t page_id1 = ctx.write_set_.back().GetPageId();
  auto *tree_in_page1 = ctx.write_set_.back().AsMut<InternalPage>();
  // 计算内面大小
  int m = tree_in_page1->GetMaxSize();
  int m1 = (m + 1) / 2;
  int m2 = m + 1 - m1;  // 这里大1了
  // 创造新内面
  page_id_t page_id2 = bpm_->NewPage();
  ctx.write_set_.push_back(bpm_->WritePage(page_id2));
  auto *tree_in_page2 = ctx.write_set_.back().AsMut<InternalPage>();
  // 初始化
  tree_in_page2->Init(internal_max_size_);
  tree_in_page2->SetSize(m2 - 1);

  // k[idx] <= key < k[idx+1]
  int idx = BplusPageKeyBinarySearch(tree_in_page1, key);
  // 应该插入的位置 idx+1
  idx++;
  // 应该插入在tree_in_page1
  if (idx <= m1) {
    for (int i = 0; i < m2; i++) {
      tree_in_page2->SetKeyAt(i, tree_in_page1->KeyAt(i + m1));
      tree_in_page2->SetValueAt(i, tree_in_page1->ValueAt(i + m1));
    }
    for (int i = m1; i >= idx; i--) {
      if (i > idx) {
        tree_in_page1->SetKeyAt(i, tree_in_page1->KeyAt(i - 1));
        tree_in_page1->SetValueAt(i, tree_in_page1->ValueAt(i - 1));
      } else if (i == idx) {
        tree_in_page1->SetKeyAt(i, key);
        tree_in_page1->SetValueAt(i, value);
      }
    }
  } else {  // 应该插入在tree_in_page2 ,idx2 是在2中应该插入的位置
    int idx2 = idx - m1 - 1;
    for (int i = 0; i < m2; i++) {
      if (i < idx2) {
        tree_in_page2->SetKeyAt(i, tree_in_page1->KeyAt(m1 + i + 1));
        tree_in_page2->SetValueAt(i, tree_in_page1->ValueAt(m1 + i + 1));
      } else if (i == idx2) {
        tree_in_page2->SetKeyAt(i, key);
        tree_in_page2->SetValueAt(i, value);
      } else {
        tree_in_page2->SetKeyAt(i, tree_in_page1->KeyAt(i + m1));
        tree_in_page2->SetValueAt(i, tree_in_page1->ValueAt(i + m1));
      }
    }
  }

  // 原页面也要修改大小
  tree_in_page1->SetSize(m1);

  // KeyType k1 =  tree_in_page1->KeyAt(1);
  KeyType k2 = tree_in_page2->KeyAt(0);
  ctx.write_set_.pop_back();
  ctx.write_set_.pop_back();

  // 如果内节点是根
  if ((ctx.IsRootPage(page_id1)) && (ctx.write_set_.empty())) {
    page_id_t page_id = bpm_->NewPage();
    InternalPage *tree_in_page = nullptr;
    // 根页面 加写锁
    ctx.write_set_.push_back(bpm_->WritePage(page_id));
    tree_in_page = ctx.write_set_.back().AsMut<InternalPage>();
    // 初始化 有几个Key 大小是多少
    tree_in_page->Init(internal_max_size_);
    tree_in_page->SetSize(1);
    // 设置值
    // tree_in_page->SetKeyAt(0, k1);
    tree_in_page->SetKeyAt(1, k2);
    tree_in_page->SetValueAt(0, page_id1);
    tree_in_page->SetValueAt(1, page_id2);
    // 更新 header_page 里面的 根节点id
    auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
    header_page->root_page_id_ = page_id;
    ctx.write_set_.pop_back();
    ctx.header_page_ = std::nullopt;
  }

  return {k2, page_id2};
}

/*****************************************************************************
 * 删除辅助函数
 *****************************************************************************/

// 删除根节点
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::DeleteRooTLeaf(const KeyType &key) -> DeleteStatus {
  Context ctx;
  // 取header 页面 ，从中取根节点页面id
  ctx.header_page_ = std::make_optional(bpm_->WritePage(header_page_id_));
  auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
  ctx.root_page_id_ = header_page->root_page_id_;
  // 树空 删除不存在的key
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return DeleteStatus::UNEXIST_KEY;
  }
  // 取根页面
  ctx.write_set_.push_back(bpm_->WritePage(ctx.root_page_id_));
  auto tree_page = ctx.write_set_.back().AsMut<BPlusTreePage>();

  // 根页面是叶节点
  if ((tree_page->IsLeafPage())) {
    auto tree_le_page = static_cast<LeafPage *>(tree_page);
    // k[idx] <= key < k[idx+1]
    // idx \in [-1 , m-1]
    int idx = BplusPageKeyBinarySearch(tree_le_page, key);
    // 找不到说明没有要删的key
    if ((idx < 0) || (comparator_(tree_le_page->KeyAt(idx), key) != 0)) {
      return DeleteStatus::UNEXIST_KEY;
    }
    int m1 = tree_le_page->GetSize();
    int m2 = m1 - 1;
    // 移动删除
    for (int i = idx; i < m2; i++) {
      tree_le_page->SetKeyAt(i, tree_le_page->KeyAt(i + 1));
      tree_le_page->SetValueAt(i, tree_le_page->ValueAt(i + 1));
    }
    // 修改叶节点大小
    tree_le_page->SetSize(m2);

    if (m2 == 0) {
      // 从根节点中删除key , 并且要记得在缓存区里面删除
      tree_le_page->SetSize(0);
      bpm_->DeletePage(header_page->root_page_id_);
      header_page->root_page_id_ = INVALID_PAGE_ID;
    }

    return DeleteStatus::SUCCESS;
  }

  return DeleteStatus::FALSE;
}

// 在B树中直接删除 , 需要输入删除的位置
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::DeleteDirect(BPlusTreePage *bp, const int &idx) {
  if (bp->IsLeafPage()) {
    auto *l1 = static_cast<LeafPage *>(bp);
    // 先在L中删除 key
    int m1 = l1->GetSize();
    int n1 = m1 - 1;
    for (int i = idx; i < n1; i++) {
      l1->SetKeyAt(i, l1->KeyAt(i + 1));
      l1->SetValueAt(i, l1->ValueAt(i + 1));
    }
    l1->SetSize(n1);
  } else {
    auto *ip1 = static_cast<InternalPage *>(bp);
    int m1 = ip1->GetSize();
    int n1 = m1-1;
    for (int i = idx; i < n1; i++) {
      ip1->SetKeyAt(i, ip1->KeyAt(i + 1));
      ip1->SetValueAt(i, ip1->ValueAt(i + 1));
    }
    ip1->SetSize(n1);
  }
}

// 乐观锁删除
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::DeleteOptimistic(const KeyType &key) -> DeleteStatus {
  Context ctx;
  LeafPage *l = nullptr;
  // 以乐观锁方式找到叶节点
  FindLeafOptimistic(ctx, l, key);
  
  if (l->GetSize() == l->GetMinSize()) {
    return DeleteStatus::BELOW_MIN;
  }
  // k[idx] <= key < k[idx+1]
  // idx \in [-1 , m-1]
  int idx = BplusPageKeyBinarySearch(l, key);
  // 找不到说明没有要删的key
  if ((idx < 0) || (comparator_(l->KeyAt(idx), key) != 0)) {
    return DeleteStatus::UNEXIST_KEY;
  }

  DeleteDirect(l, idx);

  return DeleteStatus::SUCCESS;
}

// 悲观锁删除
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::DeletePessimistic(const KeyType &key) -> DeleteStatus {
  Context ctx;
  LeafPage *tree_le_page = nullptr;

  // 以悲观锁方式找到叶节点
  // delete函数中，root结点最小值不是其他结点的minSize，key数量大于1
  FindLeafPessimistic(
      ctx, tree_le_page, key, [](const BPlusTreePage *page) { return page->GetSize() > page->GetMinSize(); },
      [](const BPlusTreePage *page) { return page->GetSize() > 1; });

  // 找到索引
  int idx = BplusPageKeyBinarySearch(tree_le_page, key);
  // 找不到说明没有要删的key
  if ((idx < 0) || (comparator_(tree_le_page->KeyAt(idx), key) != 0)) {
    return DeleteStatus::UNEXIST_KEY;
  }
  // 直接删除 调整了大小的
  DeleteDirect(tree_le_page, idx);

  auto *bp = ctx.write_set_.back().AsMut<BPlusTreePage>();
  page_id_t last_page_id = INVALID_PAGE_ID;
  // 根节点 特别处理
  while (ctx.write_set_.size() > 1) {
    // 先尝试借
    auto bor_res = FindBorrowPage(ctx, bp);
    if (bor_res.has_value()) {
      auto &[l, r, p, mid] = bor_res.value();
      BorrowDirect(l, r, p, mid);
      ctx.write_set_.pop_back();
      ctx.write_set_.pop_back();
    } else {  // 借不了就合并
      auto mer_res = FindMergePage(ctx, bp);
      auto &[l, r, p, mid] = mer_res.value();
      MergeDirect(l, r, p, mid);
      ctx.write_set_.pop_back();
      last_page_id = ctx.write_set_.back().GetPageId();
      ctx.write_set_.pop_back();
    }

    bp = ctx.write_set_.back().AsMut<BPlusTreePage>();
    if (bp->GetSize() >= bp->GetMinSize()) {
      return DeleteStatus::SUCCESS;
    }
  }

  if (bp->GetSize() == 0) {
    if (bp->IsLeafPage()) {  // 如果根节点是叶节点
      auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
      bpm_->DeletePage(header_page->root_page_id_);
      header_page->root_page_id_ = INVALID_PAGE_ID;
    } else {
      auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
      bpm_->DeletePage(header_page->root_page_id_);
      header_page->root_page_id_ = last_page_id;
    }
  }

  return DeleteStatus::SUCCESS;
}

// 节点合并
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindMergePage(Context &ctx, BPlusTreePage *bp1) -> std::optional<MoBResult> {
  auto it = ctx.write_set_.rbegin();
  ++it;
  auto *parent = it->AsMut<InternalPage>();
  int mp = parent->GetSize();

  int m1 = bp1->GetSize();
  KeyType k1;

  bool is_leaf = bp1->IsLeafPage();
  // 记录下bp的key
  if (is_leaf) {
    auto *l1 = static_cast<LeafPage *>(bp1);
    k1 = l1->KeyAt(0);
  } else {
    auto *ip1 = static_cast<InternalPage *>(bp1);
    k1 = ip1->KeyAt(1);
  }

  // auto *parent = ctx.write_set_.back().AsMut<InternalPage>();
  //  k[idx] <= k1 < k[idx+1] , idx \in [0,m]
  int idxp = BplusPageKeyBinarySearch(parent, k1);

  if (idxp > 0) {
    // 调整一下顺序 wpg0 在前 , wpg1 在后，
    // wpg0 和 wpg1 合并
    WritePageGuard wpg1 = std::move(ctx.write_set_.back());
    ctx.write_set_.pop_back();

    page_id_t page_id0 = parent->ValueAt(idxp - 1);
    WritePageGuard wpg0 = bpm_->WritePage(page_id0);
    auto *bp0 = wpg0.AsMut<BPlusTreePage>();
    int m0 = bp0->GetSize();
    if (((m0 + m1) <= bp1->GetMaxSize()) && is_leaf) {
      ctx.write_set_.push_back(std::move(wpg0));
      ctx.write_set_.push_back(std::move(wpg1));
      // ctx.wdeq_page_id_.push_back(page_id0);
      return {{bp0, bp1, parent, idxp - 1}};
    }
    // 内部节点合并 还要向父节点借 所以要+1
    if ((m0 + m1 + 1) <= bp1->GetMaxSize() && !is_leaf) {
      ctx.write_set_.push_back(std::move(wpg0));
      ctx.write_set_.push_back(std::move(wpg1));
      // ctx.wdeq_page_id_.push_back(page_id0);
      return {{bp0, bp1, parent, idxp - 1}};
    }
  }

  if (idxp < mp) {
    page_id_t page_id2 = parent->ValueAt(idxp + 1);
    WritePageGuard wpg2 = bpm_->WritePage(page_id2);
    auto *bp2 = wpg2.AsMut<BPlusTreePage>();
    int m2 = bp2->GetSize();
    if (((m2 + m1) <= bp1->GetMaxSize()) && is_leaf) {
      ctx.write_set_.push_back(std::move(wpg2));
      // ctx.wdeq_page_id_.push_back(page_id2);
      return {{bp1, bp2, parent, idxp}};
    }
    // 内部节点合并 还要向父节点借 所以要+1
    if (((m2 + m1 + 1) <= bp1->GetMaxSize()) && !is_leaf) {
      ctx.write_set_.push_back(std::move(wpg2));
      // ctx.wdeq_page_id_.push_back(page_id2);
      return {{bp1, bp2, parent, idxp}};
    }
  }

  return std::nullopt;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::MergeDirect(BPlusTreePage *l, BPlusTreePage *r, InternalPage *p, const int &mid) {
  if (l->IsLeafPage() && r->IsLeafPage()) {
    auto *l0 = static_cast<LeafPage *>(l);
    auto *l1 = static_cast<LeafPage *>(r);
    int m0 = l0->GetSize();
    int m1 = l1->GetSize();
    l0->SetSize(m1 + m0);

    for (int i = 0; i < m1; i++) {
      l0->SetKeyAt(i + m0, l1->KeyAt(i));
      l0->SetValueAt(i + m0, l1->ValueAt(i));
    }
    // 修改指向
    l0->SetNextPageId(l1->GetNextPageId());
    // 删除 l1
    l1->SetSize(0);
    l1->SetNextPageId(INVALID_PAGE_ID);
  } else if (!l->IsLeafPage() && !r->IsLeafPage()) {
    auto *ip0 = static_cast<InternalPage *>(l);
    auto *ip1 = static_cast<InternalPage *>(r);
    int m0 = ip0->GetSize();
    int m1 = ip1->GetSize();
    // 这里的 +1 是因为父节点必须要下来才行
    ip0->SetSize(m1 + m0 + 1);

    ip0->SetKeyAt(1 + m0, p->KeyAt(mid + 1));
    ip0->SetValueAt(1 + m0, ip1->ValueAt(0));

    for (int i = 1; i <= m1; i++) {
      ip0->SetKeyAt(i + m0 + 1, ip1->KeyAt(i));
      ip0->SetValueAt(i + m0 + 1, ip1->ValueAt(i));
    }
    // 删除 ip1
    ip1->SetSize(0);
  }

  bpm_->DeletePage(p->ValueAt(mid + 1));
  // 更新父节点大小
  int mp = p->GetSize();
  // mid+2 移到 mid+1
  for (int i = mid + 1; i < mp; i++) {
    p->SetKeyAt(i, p->KeyAt(i + 1));
    p->SetValueAt(i, p->ValueAt(i + 1));
  }
  p->SetSize(mp - 1);
}

// 这个函数的的关键是找到借的节点
// 节点的借 bp1 对应这 ctx.write_set_.back
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindBorrowPage(Context &ctx, BPlusTreePage *bp1) -> std::optional<MoBResult> {
  auto it = ctx.write_set_.rbegin();
  ++it;
  auto *parent = it->AsMut<InternalPage>();
  int mp = parent->GetSize();

  int m1 = bp1->GetSize();
  KeyType k1;
  bool is_leaf = bp1->IsLeafPage();

  // 记录下bp的key
  if (is_leaf) {
    auto *l1 = static_cast<LeafPage *>(bp1);
    k1 = l1->KeyAt(0);
  } else if (!is_leaf) {
    auto *ip1 = static_cast<InternalPage *>(bp1);
    k1 = ip1->KeyAt(1);
  }

  // auto *parent = ctx.write_set_.back().AsMut<InternalPage>();
  //  k[idx] <= k1 < k[idx+1] , idx \in [0,m]
  int idxp = BplusPageKeyBinarySearch(parent, k1);
  int minn = bp1->GetMinSize();
  if (idxp > 0) {
    page_id_t page_id0 = parent->ValueAt(idxp - 1);
    WritePageGuard wpg0 = bpm_->WritePage(page_id0);
    auto *bp0 = wpg0.AsMut<BPlusTreePage>();
    int m0 = bp0->GetSize();
    // 因为 m1 == min -1 ,  若 (m0-1) >= minn
    if (((m0 - 1) >= minn) && ((minn - 1) == m1)) {
      ctx.write_set_.push_back(std::move(wpg0));
      // ctx.wdeq_page_id_.push_back(page_id0);
      return {{bp0, bp1, parent, idxp - 1}};
    }
  }

  if (idxp < mp) {
    page_id_t page_id2 = parent->ValueAt(idxp + 1);
    WritePageGuard wpg2 = bpm_->WritePage(page_id2);
    auto *bp2 = wpg2.AsMut<BPlusTreePage>();
    int m2 = bp2->GetSize();
    if (((m2 - 1) >= minn) && ((minn - 1) == m1)) {
      ctx.write_set_.push_back(std::move(wpg2));
      // ctx.wdeq_page_id_.push_back(page_id2);
      return {{bp1, bp2, parent, idxp}};
    }
  }

  return std::nullopt;
}

// 统一 左节点 借给 右节点 ,  p [mid]的 value 是l  , mid ,l ,mid+1,r
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::BorrowDirect(BPlusTreePage *l, BPlusTreePage *r, InternalPage *p, const int &mid) {
  if (l->IsLeafPage() && r->IsLeafPage()) {
    auto *c0 = static_cast<LeafPage *>(l);
    auto *c1 = static_cast<LeafPage *>(r);
    int m0 = c0->GetSize();
    int m1 = c1->GetSize();
    // r 向 l借
    if (m0 > m1) {
      c1->SetSize(m1 + 1);
      for (int i = m1; i >= 1; i--) {
        c1->SetKeyAt(i, c1->KeyAt(i - 1));
        c1->SetValueAt(i, c1->ValueAt(i - 1));
      }
      c1->SetKeyAt(0, c0->KeyAt(m0 - 1));
      c1->SetValueAt(0, c0->ValueAt(m0 - 1));
      c0->SetSize(m0 - 1);
      // 修改父key
      p->SetKeyAt(mid + 1, c1->KeyAt(0));
    } else {  // l 向 r 借
      c0->SetSize(m0 + 1);
      c0->SetKeyAt(m0, c1->KeyAt(0));
      c0->SetValueAt(m0, c1->ValueAt(0));
      for (int i = 1; i < m1; i++) {
        c1->SetKeyAt(i - 1, c1->KeyAt(i));
        c1->SetValueAt(i - 1, c1->ValueAt(i));
      }
      c1->SetSize(m1 - 1);
      // 修改父key
      p->SetKeyAt(mid + 1, c1->KeyAt(0));
    }
  } else if (!l->IsLeafPage() && !r->IsLeafPage()) {
    auto *c0 = static_cast<InternalPage *>(l);
    auto *c1 = static_cast<InternalPage *>(r);
    int m0 = c0->GetSize();
    int m1 = c1->GetSize();
    // r 向 l 借 , r右移
    if (m1 < m0) {
      m1++;
      c1->SetSize(m1);
      for (int i = m1; i > 0; i--) {
        if (i > 1) {
          c1->SetKeyAt(i, c1->KeyAt(i - 1));
        }
        c1->SetValueAt(i, c1->ValueAt(i - 1));
      }
      // 父节点下垂调整子节点
      c1->SetKeyAt(1, p->KeyAt(mid + 1));
      c1->SetValueAt(0, c0->ValueAt(m0));
      // 父节点也要更新
      p->SetKeyAt(mid + 1, c0->KeyAt(m0));

      c0->SetSize(m0 - 1);
    } else {  // l 向 r 借 ， r左移
      m0++;
      c0->SetSize(m0);
      // 父节点下垂调整子节点
      c0->SetKeyAt(m0, p->KeyAt(mid+1));
      c0->SetValueAt(m0, c1->ValueAt(0));
      // 父节点也要更新
      p->SetKeyAt(mid + 1, c1->KeyAt(1));
      for (int i = 0; i < m1; i++) {
        if (i > 0) {
          c1->SetKeyAt(i, c1->KeyAt(i + 1));
        }
        c1->SetValueAt(i, c1->ValueAt(i + 1));
      }
      c1->SetSize(m1 - 1);
    }
  }
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;

template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;

template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;

template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;

template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
