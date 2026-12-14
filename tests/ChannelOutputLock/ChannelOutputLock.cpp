#include <Common/TestBackend.h>

#include <chrono>
#include <future>
#include <thread>

#include <gtest/gtest.h>

#include <Logme/Logme.h>

namespace
{
  Logme::ID OutputLockChannelID{ "channel-output-lock" };
  Logme::ChannelPtr OutputLockChannel;
  std::shared_ptr<TestBackend> OutputLockBackend;
}

TEST(ChannelOutputLock, BlocksOtherThreadsAndAllowsNestedOutput)
{
  OutputLockBackend->Clear();

  const uint64_t accessCount = OutputLockChannel->GetAccessCount();
  std::promise<void> started;
  std::future<void> worker;

  {
    auto outputLock = OutputLockChannel->LockOutput();

    worker = std::async(std::launch::async, [&started]()
    {
      started.set_value();
      LogmeI(OutputLockChannelID, "worker");
    });

    started.get_future().wait();
    EXPECT_EQ(worker.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout);
    EXPECT_EQ(OutputLockChannel->GetAccessCount(), accessCount);

    LogmeI(OutputLockChannelID, "owner");

    EXPECT_EQ(OutputLockChannel->GetAccessCount(), accessCount + 1);
    ASSERT_EQ(OutputLockBackend->History.size(), 1u);
    EXPECT_EQ(OutputLockBackend->History[0], "owner");
  }

  worker.get();

  EXPECT_EQ(OutputLockChannel->GetAccessCount(), accessCount + 2);
  ASSERT_EQ(OutputLockBackend->History.size(), 2u);
  EXPECT_EQ(OutputLockBackend->History[0], "owner");
  EXPECT_EQ(OutputLockBackend->History[1], "worker");
}

TEST(ChannelOutputLock, AccessCountAvailableAfterLinkedOutput)
{
  Logme::ID id{ "channel-output-lock-source" };
  auto source = Logme::Instance->CreateChannel(id);
  source->SetFilterLevel(Logme::LEVEL_DEBUG);
  source->AddLink(OutputLockChannel);

  const uint64_t before = source->GetAccessCount();
  LogmeI(source, "linked");

  std::thread reader([&]()
  {
    // Probe first so a leaked lock fails the test instead of hanging the reader.
    auto lock = source->GetDataLock().TryLock();
    ASSERT_TRUE(lock);
    EXPECT_EQ(source->GetAccessCount(), before + 1);
  });
  reader.join();

  source->RemoveLink();
  Logme::Instance->DeleteChannel(id);
}

int main(int argc, char* argv[])
{
  ::testing::InitGoogleTest(&argc, argv);

  OutputLockChannel = Logme::Instance->CreateChannel(OutputLockChannelID);
  OutputLockChannel->RemoveBackends();

  Logme::OutputFlags flags;
  flags.Value = 0;
  OutputLockChannel->SetFlags(flags);
  OutputLockChannel->SetFilterLevel(Logme::LEVEL_DEBUG);

  OutputLockBackend = std::make_shared<TestBackend>(OutputLockChannel);
  OutputLockChannel->AddBackend(OutputLockBackend);

  return RUN_ALL_TESTS();
}
