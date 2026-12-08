#ifndef COMPLETION_QUEUE_HPP
#define COMPLETION_QUEUE_HPP

#include "runtime/DatagramCompletion.hpp"
#include "runtime/WorkQueue.hpp"

namespace runtime {

using CompletionQueue = WorkQueue<DatagramCompletion>;

}

#endif