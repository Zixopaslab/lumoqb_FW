#pragma once
#include <atomic>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <memory>
#include <new>

// One producer and one consumer; reset only after both have stopped.
// Small allocation blocks tolerate TLS heap fragmentation.
class LumoPcmQueue {
  static constexpr size_t blockSize=2048,blockCount=6,cycle=blockSize*blockCount*2;
  std::unique_ptr<uint8_t[]> blocks[blockCount];
  std::atomic<size_t> written{0},consumed{0};
  LumoPcmQueue()=default;
public:
  static constexpr size_t capacity=blockSize*blockCount;
  static LumoPcmQueue* create(){
    auto* queue=new(std::nothrow) LumoPcmQueue;
    if(!queue)return nullptr;
    for(auto& block:queue->blocks){block.reset(new(std::nothrow) uint8_t[blockSize]);if(!block){delete queue;return nullptr;}}
    return queue;
  }
  void reset(){consumed.store(0);written.store(0);}
  size_t size()const{return (written.load(std::memory_order_acquire)+cycle-consumed.load(std::memory_order_acquire))%cycle;}
  size_t push(const uint8_t* data,size_t count){
    const size_t at=written.load(std::memory_order_relaxed),read=consumed.load(std::memory_order_acquire);
    if(count>capacity-(at+cycle-read)%cycle)return 0;
    size_t done=0;
    while(done<count){const size_t pos=(at+done)%capacity,offset=pos%blockSize;
      const size_t n=count-done<blockSize-offset?count-done:blockSize-offset;
      memcpy(blocks[pos/blockSize].get()+offset,data+done,n);done+=n;}
    written.store((at+count)%cycle,std::memory_order_release);return count;
  }
  size_t pop(uint8_t* data,size_t count){
    const size_t at=consumed.load(std::memory_order_relaxed),write=written.load(std::memory_order_acquire);
    const size_t available=(write+cycle-at)%cycle;
    if(count>available)count=available;
    size_t done=0;
    while(done<count){const size_t pos=(at+done)%capacity,offset=pos%blockSize;
      const size_t n=count-done<blockSize-offset?count-done:blockSize-offset;
      memcpy(data+done,blocks[pos/blockSize].get()+offset,n);done+=n;}
    consumed.store((at+count)%cycle,std::memory_order_release);return count;
  }
};
