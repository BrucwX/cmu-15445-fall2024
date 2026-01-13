#include "storage/index/b_plus_tree.h"
#include <optional>
#include <vector>
#include "common/config.h"
#include "storage/index/b_plus_tree_debug.h"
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
  // Declaration of context instance.
  return !static_cast<bool>(IsEmpty());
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
  InsertResult ir = InsertEmptyTree(key,value);
  // 成功插入空树
  if ( ir == InsertResult::SUCCESS ) {
    return true;
  }
  ir = InsertOptimistic(key,value);
  // 乐观锁插入成功
  if ( ir == InsertResult::SUCCESS ) {
    return true ;
  }
  // 乐观锁失败 有重复Key
  if ( ir == InsertResult::DUPLICATE_KEY ) {
    return false;
  }

  ir = InsertPessimistic(key,value);
  // 悲观锁插入成功
  return static_cast<bool>(ir == InsertResult::SUCCESS);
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
  // Declaration of context instance.
  Context ctx;
  (void)ctx;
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
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t {
  ReadPageGuard guard = bpm_->ReadPage(header_page_id_);
  auto root_page = guard.As<BPlusTreeHeaderPage>();
  return root_page->root_page_id_;
}


/*****************************************************************************
 * 辅助函数
 *****************************************************************************/
/*
*  返回l , k[l] <= key , k[l+1] > key
*  叶节点:最后返回的是-1 说明key比所有值都小
*  叶节点:最后返回的是n-1 说明key比所有值都大 
*  [ key_array_[0] , key_array_[1] )
*/
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::LeafPageKeyBinarySearch(const LeafPage *page_leaf, const KeyType &key) -> int{
  int l = -1 ;
  int r = page_leaf->GetSize() ;
  int m = 0;
  while( (l+1) < r) {
    m = l + (r-l)/2;
    // 保证左边始终 <=
    if( comparator_( page_leaf->KeyAt(m) , key ) <= 0 ) {
      l = m;
    } else {
      r = m;
    }
  }
  return l;
}

/*
*  返回l , k[l] <= key , k[l+1] > key
*  内节点:最后返回的是0 说明key比所有值都小
*  内节点:最后返回的是n-1 说明key比所有值都大
*  [ key_array_[1] , key_array_[2] )
*/
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InternalPageKeyBinarySearch(const InternalPage *page_internal, const KeyType &key) -> int{
  int l = 0 ;
  int r = page_internal->GetSize();
  int m = 0;
  while( (l+1) < r) {
    m = l + (r-l)/2;
    // 保证左边始终 <=
    if( comparator_( page_internal->KeyAt(m) , key ) <= 0 ) {
      l = m;
    } else {
      r = m;
    }
  }  
  return l;
}

// 插入空树 B树高度是1的情况下 只有叶节点 没有内部节点
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertEmptyTree(const KeyType &key, const ValueType &value) -> InsertResult{
  // header_page 写锁 , 因为是空树 必修改 
  WritePageGuard header_guard = bpm_->WritePage(header_page_id_);
  auto header_page = header_guard.AsMut<BPlusTreeHeaderPage>();

  if( header_page->root_page_id_ == INVALID_PAGE_ID){
    // 创建root节点 初始化
    page_id_t page_id = bpm_->NewPage();
    auto w_guard = bpm_->WritePage(page_id);
    auto *leaf_page = w_guard.AsMut<LeafPage>();
    leaf_page->Init();
    // 设置root节点值
    leaf_page->SetKeyAt(0, key);
    leaf_page->SetValueAt(0, value);
    // 要随时记得修改结点的size_值
    leaf_page->SetSize(1);
    // 修改 header_page 里面的 root_page_id
    header_page->root_page_id_ = page_id;
    return InsertResult::SUCCESS;
  }

  return InsertResult::FALSE;
}

// 叶节点插入值 , 遇到重复值返回失败
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertInLeaf(LeafPage *L, const KeyType &key, const ValueType &value) -> InsertResult{
  
  int m = L->GetSize();
  // 如果已经满
  if( m == L->GetMaxSize() ) {
    return InsertResult::TREE_FULL;
  }

  int r = m-1 ;
  // L.key[l] <= key < L.key[l+1] 或者 key < L.key[0]
  int l = LeafPageKeyBinarySearch(L , key);

  // 若 l<0 key 一定不存在
  // 这个key 已经存在了 插入失败 , 
  if( ( l>=0 ) && (comparator_(L->KeyAt(l) , key)==0)  ) {
    return InsertResult::DUPLICATE_KEY;
  }
  
  // 说明 L.key[l] < key < L.key[l+1] 或者 key < L.key[l+1] , l==-1
  // 说明应该插入的位置是 l+1
  l++;

  // 设置叶节点大小
  L->SetSize(m+1);

  for(int i = r ; i > l ; i--){
    L->SetKeyAt(i+1, L->KeyAt(i));
    L->SetValueAt(i+1, L->ValueAt(i));
  }

  L->SetKeyAt(l, key);
  L->SetValueAt(l, value);
  return InsertResult::SUCCESS;
}

// 乐观锁 默认插入过程中不会改变结构
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertOptimistic(const KeyType &key, const ValueType &value) -> InsertResult{
  Context ctx;
  // HeaderPage 加读锁
  ctx.header_page_ = std::make_optional(bpm_->WritePage(header_page_id_))  ;
  ctx.root_page_id_ = ctx.header_page_.value().As<BPlusTreeHeaderPage>()->root_page_id_;

  int idx = -1;
  const BPlusTreePage *tree_page = nullptr;
  const InternalPage *tree_in_page = nullptr;
  LeafPage *tree_le_page = nullptr;
  page_id_t page_id = ctx.root_page_id_;

  // 根节点加读锁
  ctx.read_set_.push_back( bpm_->ReadPage( page_id ) ); 
  tree_page = ctx.read_set_.back().As< BPlusTreePage>();
  // 根节点为叶节点, HeaderPage无法解锁
  if( tree_page->IsLeafPage() ) {
    ctx.read_set_.pop_front();
    ctx.write_set_.push_back( bpm_->WritePage( page_id ) );
    tree_le_page = ctx.write_set_.back().AsMut<LeafPage>();
    /*
    // 根节点满 失败
    if( tree_le_page->GetSize() == tree_le_page->GetMaxSize() ) {
      return InsertResult::TREE_FULL;
    }
    */
    // 根节点插入
    return InsertInLeaf(tree_le_page, key , value);
  }

  // 根节点非叶节点, HeaderPage 解锁
  ctx.header_page_ = std::nullopt;

  // 寻找叶节点
  while( !tree_page->IsLeafPage() ){
    // 转为内部节点
    tree_in_page = static_cast<const InternalPage *>(tree_page);
    // key_array_[idx] <= key < key_array_[idx+1] , idx [0,n-1]
    idx = InternalPageKeyBinarySearch(tree_in_page , key);
    // 读取下一页id
    page_id = tree_in_page->ValueAt(idx);
    // 子页 压入读队列尾
    ctx.read_set_.push_back( bpm_->ReadPage( page_id ) ); 
    tree_page = ctx.read_set_.back().As<BPlusTreePage>();
    // 父页 弹出读队列头
    ctx.read_set_.pop_front();
  }
  // 叶节点 解读锁 上写锁
  ctx.read_set_.pop_front();
  ctx.write_set_.push_back( bpm_->WritePage( page_id ) );
  tree_le_page = ctx.write_set_.back().AsMut<LeafPage>();
  /*
  // 根节点满 失败
  if( tree_le_page->GetSize() == tree_le_page->GetMaxSize() ) {
    return false;
  }
  */
  // 根节点插入
  return InsertInLeaf(tree_le_page, key , value);
}

// 悲观锁
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::InsertPessimistic(const KeyType &key, const ValueType &value) -> InsertResult{
  Context ctx;

  // header_page 加写锁
  ctx.header_page_ = std::make_optional( bpm_->WritePage( header_page_id_ ) );
  ctx.root_page_id_ = ctx.header_page_->AsMut<BPlusTreeHeaderPage>()->root_page_id_;

  int idx = -1;
  page_id_t page_id = ctx.root_page_id_;
  BPlusTreePage *tree_page = nullptr;
  InternalPage *tree_in_page = nullptr;
  LeafPage *tree_le_page = nullptr;

  // 根页面 加写锁
  ctx.write_set_.push_back( bpm_->WritePage(page_id)  );
  tree_page = ctx.write_set_.back().AsMut<BPlusTreePage>();
  // 根页面不满 header_page 去写锁
  if( tree_page->GetSize() < tree_page->GetMaxSize() ) {
    ctx.header_page_ = std::nullopt;
  }
  
  while( !tree_page->IsLeafPage() ){
    // 取child_page_id
    tree_in_page = static_cast< InternalPage *>(tree_page);
    idx = InternalPageKeyBinarySearch(tree_in_page , key);
    page_id = tree_in_page->ValueAt(idx);
    // child_page_id 加写锁
    ctx.write_set_.push_back( bpm_->WritePage(page_id)  );
    tree_page = ctx.write_set_.back().AsMut<BPlusTreePage>();
    // 如果 当前页面未满 则父节点都安全
    if( tree_page->GetSize() < tree_page->GetMaxSize() ){
       if( ctx.header_page_.has_value() ){
          ctx.header_page_ = std::nullopt;
       }
       while( ctx.write_set_.size() > 1){
         ctx.write_set_.pop_front();
       }
    }
  }
  // 转叶节点
  tree_le_page = static_cast<LeafPage*>(tree_page);
  // 叶节点未满 直接插入
  if ( tree_le_page->GetSize() < tree_page->GetMaxSize() ) {
      return InsertInLeaf(tree_le_page, key, value);
  }

  // k[ idx ] <= key < k[ idx+1 ]
  idx = LeafPageKeyBinarySearch(tree_le_page , key);
  if( (idx >= 0) && comparator_( tree_le_page->KeyAt(idx) ,key ) == 0 ) {
    return InsertResult::DUPLICATE_KEY;
  }

  // k[ idx ] < key < k[ idx+1 ]
  // 应该插入的位置是 idx+1
  idx++;

  // Split叶节点
  SplitResultPair res = SplitLeafPage(ctx ,tree_le_page, idx, key, value);
  KeyType k2 = res.right_.key_;
  page_id_t p2 = res.right_.value_;

    // Split叶节点
  while( !ctx.write_set_.empty() ){
    res = SplitInternalPage(ctx , k2, p2);
    k2 = res.right_.key_;
    p2 = res.right_.value_;
  }

  return InsertResult::SUCCESS;
}

// 分裂叶节点 idx为应该插入的位置  
// 如0:1 1:2 2:5 插入 3 插入位置是2 
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::SplitLeafPage(Context &ctx, LeafPage *tree_le_page1, const int &idx, const KeyType &key, const ValueType &value) -> SplitResultPair{
  // 输入叶面的id
  page_id_t page_id1 = ctx.write_set_.back().GetPageId();
  // 计算叶面大小
  int m = tree_le_page1->GetMaxSize();
  int hm = (m+1)/2;
  // 创建新叶面
  LeafPage *tree_le_page2 = nullptr;
  page_id_t page_id2 = bpm_->NewPage();
  ctx.write_set_.push_back( bpm_->WritePage(page_id2) );
  tree_le_page2 = ctx.write_set_.back().AsMut<LeafPage>();
  // 创建后记得初始化
  tree_le_page2->Init();
  tree_le_page2->SetSize(m-hm+1);
  // 修改next_pid
  tree_le_page2->SetNextPageId( tree_le_page1->GetNextPageId() );
  tree_le_page1->SetNextPageId( page_id2 );

  // 创建临时变量拷贝
  {
    std::vector<KeyType> kv;
    std::vector<ValueType> vv;
    kv.reserve(m+1);
    vv.reserve(m+1);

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
      if( i< hm) {
        tree_le_page1->SetKeyAt( i , kv[i]);
        tree_le_page1->SetValueAt(i, vv[i]);
      } else {
        tree_le_page2->SetKeyAt( i , kv[i]);
        tree_le_page2->SetValueAt(i, vv[i]);
      }
    }
  }

  KeyType k1 =  tree_le_page1->KeyAt(0);
  KeyType k2 =  tree_le_page2->KeyAt(0);
  ctx.write_set_.pop_back();
  ctx.write_set_.pop_back();

  // 如果叶节点是根
  if( ( ctx.IsRootPage(page_id1) )&&(ctx.write_set_.empty()) ){

    page_id_t page_id = bpm_->NewPage();
    InternalPage *tree_in_page = nullptr;
    // 根页面 加写锁
    ctx.write_set_.push_back( bpm_->WritePage(page_id)  );
    tree_in_page = ctx.write_set_.back().AsMut<InternalPage>();
    // 初始化 
    tree_in_page->Init();
    tree_in_page->SetSize(2);
    // 设置值
    tree_in_page->SetKeyAt(0, k1);
    tree_in_page->SetKeyAt(1, k2);
    tree_in_page->SetValueAt(0, page_id1);
    tree_in_page->SetValueAt(1, page_id2);
    // 更新 header_page 里面的 根节点id
    auto header_page =  ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
    header_page->root_page_id_ = page_id;
    ctx.write_set_.pop_back();
    ctx.header_page_ = std::nullopt;
  }

  return { {k1 , page_id1} , {k2 , page_id2} };
}

// 分裂叶节点
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::SplitInternalPage(Context &ctx, const KeyType &key, const page_id_t &value) -> SplitResultPair{
  page_id_t page_id1 = ctx.write_set_.back().GetPageId();
  auto *tree_in_page1 = ctx.write_set_.back().AsMut<InternalPage>();
  // 计算内面大小
  int m = tree_in_page1->GetMaxSize();
  int hm = (m+1)/2;
  // 创造新内面
  page_id_t page_id2 = bpm_->NewPage();
  ctx.write_set_.push_back( bpm_->WritePage(page_id2) );
  auto *tree_in_page2 = ctx.write_set_.back().AsMut<InternalPage>();
  // 初始化
  tree_in_page2->Init();
  tree_in_page2->SetSize(m+1-hm);

  // k[idx] <= key < k[idx+1]
  int idx = InternalPageKeyBinarySearch(tree_in_page1, key);
  // 应该插入的位置 idx+1
  idx++;

  // 创建临时变量拷贝
  {
    std::vector<KeyType> kv;
    std::vector<page_id_t> vv;
    kv.reserve(m+1);
    vv.reserve(m+1);

    for (int i = 0; i <= m; i++) {
      if (i < idx) {
        kv.push_back(tree_in_page1->KeyAt(i));
        vv.push_back(tree_in_page1->ValueAt(i));
      } else if (i > idx) {
        kv.push_back(tree_in_page1->KeyAt(i - 1));
        vv.push_back(tree_in_page1->ValueAt(i - 1));
      } else {
        kv.push_back(key);
        vv.push_back(value);
      }
    }

    for (int i = 0; i <= m; i++) {
      if( i< hm) {
        tree_in_page1->SetKeyAt( i , kv[i]);
        tree_in_page1->SetValueAt(i, vv[i]);
      } else {
        tree_in_page2->SetKeyAt( i , kv[i]);
        tree_in_page2->SetValueAt(i, vv[i]);
      }
    }
  }

  KeyType k1 =  tree_in_page1->KeyAt(0);
  KeyType k2 =  tree_in_page2->KeyAt(0);
  ctx.write_set_.pop_back();
  ctx.write_set_.pop_back();

  // 如果内节点是根
  if( ( ctx.IsRootPage(page_id1) )&&(ctx.write_set_.empty()) ){

    page_id_t page_id = bpm_->NewPage();
    InternalPage *tree_in_page = nullptr;
    // 根页面 加写锁
    ctx.write_set_.push_back( bpm_->WritePage(page_id)  );
    tree_in_page = ctx.write_set_.back().AsMut<InternalPage>();
    // 初始化 
    tree_in_page->Init();
    tree_in_page->SetSize(2);
    // 设置值
    tree_in_page->SetKeyAt(0, k1);
    tree_in_page->SetKeyAt(1, k2);
    tree_in_page->SetValueAt(0, page_id1);
    tree_in_page->SetValueAt(1, page_id2);
    // 更新 header_page 里面的 根节点id
    auto header_page =  ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
    header_page->root_page_id_ = page_id;
    ctx.write_set_.pop_back();
    ctx.header_page_ = std::nullopt;
  }

  return { {k1 , page_id1} , {k2 , page_id2} };
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;

template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;

template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;

template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;

template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
