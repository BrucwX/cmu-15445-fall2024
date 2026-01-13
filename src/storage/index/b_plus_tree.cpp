#include "storage/index/b_plus_tree.h"
#include "storage/index/b_plus_tree_debug.h"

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
  if ( IsEmpty() ) {
    return false;
  }

  Context ctx;
  ctx.root_page_id_ = GetRootPageId();
  auto r_guard = bpm_->ReadPageGuard(ctx.root_page_id_);
  ctx.read_set_.push_back( r_guard );
  // 这里得到的是指针
  auto tree_page = r_guard.As<BPlusTreePage>();

  while( !tree_page->IsLeafPage() ){
    int nex_lev_idx = InternalPageKeyBinarySearch(tree_page, key);
    if( nex_lev_idx < 1 ){
      return false;
    }

    auto tree_in_page = static_cast<InternalPage *>(tree_page); 
    page_id_t page_id = tree_in_page->ValueAt(nex_lev_idx);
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
  // Declaration of context instance.
  Context ctx;
  (void)ctx;
  return false;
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
*  l是最大的key_idx 
*  满足 key_array_[key_idx] <= key
*  叶节点:最后返回的是-1 说明key比所有值都小
*  叶节点:最后返回的是n 说明key比所有值都大 
*/
INDEX_TEMPLATE_ARGUMENTS
auto LeafPageKeyBinarySearch(const LeafPage *page_leaf, const KeyType &key) -> int{
  int l = -1 , r =  = page->GetSize() , m = -100;
  while( (l+1) < r) {
    m = l + (r-l)/2;
    if( comparator_( page_leaf.KeyAt(m) , key ) <= 0 ) {
      l = m;
    } else {
      r = m;
    }
  }
  return l;
}

/*
*  l是最大的key_idx 
*  满足 key_array_[key_idx] <= key
*  内节点:最后返回的是0 说明key比所有值都小
*  内节点:最后返回的是n 说明key比所有值都大 
*/
INDEX_TEMPLATE_ARGUMENTS
auto InternalPageKeyBinarySearch(const InternalPage *page_internal, const KeyType &key) -> int{
  int l = 0 , r = page->GetSize(), m = -100;
  while( (l+1) < r) {
    m = l + (r-l)/2;
    if( comparator_( page_internal.KeyAt(m) , key ) <= 0 ) {
      l = m;
    } else {
      r = m;
    }
  }  
  return l;
}

// 叶节点插入值
auto Insert_in_leaf(LeafPage *L, const KeyType &key, const ValueType &value){
  int r = L->GetSize()-1 ;
  int l = LeafPageKeyBinarySearch(L , key);

  for(int i = r ; i > l ; i--){
    L->key_array_[i+1] = L->key_array_[i]; 
    L->rid_array_[i+1] = L->rid_array_[i];
  }

  L->key_array_[l] = key; 
  L->rid_array_[l] = value;

}

/*
* 向左sibling结点借用键值的函数
*/
void BorrowFromLeft(BPlusTreePage *page, BPlusTreePage *left_page, BPlusTreePage *parent_page, int index){
  ;
}


template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;

template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;

template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;

template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;

template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
