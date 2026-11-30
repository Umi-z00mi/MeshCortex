#include "meshcortex/message_queue.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{

void require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

}

int main()
{
    try
    {
        meshcortex::MessageQueue<int> queue(1);
        require(queue.push(7), "queue should accept an item");
        require(!queue.push(8), "bounded queue should reject excess items");

        int value = 0;
        require(queue.pop(value) && value == 7, "queue should return its item");

        bool wokeOnClose = false;
        std::thread consumer([&]
                             {
                                 int unused = 0;
                                 wokeOnClose = !queue.pop(unused);
                             });
        queue.close();
        consumer.join();
        require(wokeOnClose, "closing the queue should wake blocked consumers");
        require(!queue.push(9), "closed queue should reject new items");

        meshcortex::MessageQueue<int> drainingQueue(2);
        require(drainingQueue.push(1), "draining queue should accept an item");
        drainingQueue.close();
        require(drainingQueue.pop(value) && value == 1,
                "closing should preserve pending items by default");
        require(!drainingQueue.pop(value), "closed empty queue should finish");

        meshcortex::MessageQueue<int> discardingQueue(2);
        require(discardingQueue.push(1), "discarding queue should accept an item");
        discardingQueue.close(true);
        require(!discardingQueue.pop(value),
                "close with discard should remove pending items");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
