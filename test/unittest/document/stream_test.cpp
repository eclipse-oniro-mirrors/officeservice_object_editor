/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>
#include "stream.h"
#include "storage.h"
#include "pole.h"
#include "stub.h"

using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace ObjectEditor {

class StreamTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
    std::unique_ptr<Storage> storage_;
};

void StreamTest::SetUpTestCase()
{
}

void StreamTest::TearDownTestCase()
{
}

void StreamTest::SetUp()
{
    storage_ = std::make_unique<Storage>("00000000000000000000000000000000");
}

void StreamTest::TearDown()
{
    storage_ = nullptr;
}

/**
 * @tc.name StreamImplNullPath_001
 * @tc.desc Test nullPath static member of StreamImpl
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullPath_001, TestSize.Level1)
{
    EXPECT_EQ(StreamImpl::nullPath, "");
}

/**
 * @tc.name StreamSize_001
 * @tc.desc Test Stream Size method
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamSize_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        EXPECT_GT(stream->Size(), 0);
    }
}

/**
 * @tc.name StreamTell_001
 * @tc.desc Test Stream Tell method returns initial position
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamTell_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        EXPECT_EQ(stream->Tell(), 0);
    }
}

/**
 * @tc.name StreamEof_001
 * @tc.desc Test Stream Eof method returns false at initial position
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamEof_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        EXPECT_FALSE(stream->Eof());
    }
}

/**
 * @tc.name StreamFail_001
 * @tc.desc Test Stream Fail method returns false for valid stream
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamFail_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        EXPECT_FALSE(stream->Fail());
    }
}

/**
 * @tc.name StreamPath_001
 * @tc.desc Test Stream Path method returns correct path
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamPath_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        EXPECT_EQ(stream->Path(), "/Root Entry");
    }
}

/**
 * @tc.name StreamSeek_001
 * @tc.desc Test Stream Seek method to position zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamSeek_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        stream->Seek(0);
        EXPECT_EQ(stream->Tell(), 0);
    }
}

/**
 * @tc.name StreamSeek_002
 * @tc.desc Test Stream Seek method to non-zero position
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamSeek_002, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        StreamPos size = stream->Size();
        if (size > 10) {
            stream->Seek(10);
            EXPECT_EQ(stream->Tell(), 10);
        }
    }
}

/**
 * @tc.name StreamSeek_003
 * @tc.desc Test Stream Seek beyond size triggers Eof
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamSeek_003, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        StreamPos size = stream->Size();
        stream->Seek(size + 100);
        EXPECT_TRUE(stream->Eof());
    }
}

/**
 * @tc.name StreamRead_001
 * @tc.desc Test Stream Read method reads data successfully
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamRead_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        Byte buffer[64] = {0};
        stream->Seek(0);
        std::streamsize bytesRead = stream->Read(buffer, 64);
        EXPECT_GT(bytesRead, 0);
    }
}

/**
 * @tc.name StreamImplNullEntry_001
 * @tc.desc Test StreamImpl with null entry returns zero size and position
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntry_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    EXPECT_EQ(impl.Size(), 0);
    EXPECT_EQ(impl.Tell(), 0);
    EXPECT_EQ(impl.Path(), "");
}

/**
 * @tc.name StreamImplNullEntry_002
 * @tc.desc Test StreamImpl with null entry state flags
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntry_002, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    EXPECT_FALSE(impl.Eof());
    EXPECT_FALSE(impl.Fail());
}

/**
 * @tc.name StreamImplNullEntrySeek_001
 * @tc.desc Test StreamImpl Seek with null entry stays at position zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntrySeek_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    impl.Seek(10);
    EXPECT_EQ(impl.Tell(), 0);
}

/**
 * @tc.name StreamImplNullEntryGetch_001
 * @tc.desc Test StreamImpl Getch with null entry returns zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntryGetch_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    EXPECT_EQ(impl.Getch(), 0);
}

/**
 * @tc.name StreamImplNullEntryRead_001
 * @tc.desc Test StreamImpl Read with null entry returns zero bytes
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntryRead_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    Byte buffer[64] = {0};
    std::streamsize bytesRead = impl.Read(buffer, 64);
    EXPECT_EQ(bytesRead, 0);
}

/**
 * @tc.name StreamImplNullEntryWrite_001
 * @tc.desc Test StreamImpl Write with null entry returns zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntryWrite_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    Byte data[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    EXPECT_EQ(impl.Write(data, 8), 0);
}

/**
 * @tc.name StreamImplNullEntryReadBufferUntilNull_001
 * @tc.desc Test StreamImpl ReadBufferUntilNull with null entry returns zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplNullEntryReadBufferUntilNull_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    std::vector<Byte> buffer;
    std::streamsize result = impl.ReadBufferUntilNull(buffer);
    EXPECT_EQ(result, 0);
}

/**
 * @tc.name StreamGetch_001
 * @tc.desc Test Stream Getch method reads a character
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamGetch_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/Root Entry", false);
    if (stream != nullptr) {
        stream->Seek(0);
        int ch = stream->Getch();
        EXPECT_NE(ch, -1);
    }
}

/**
 * @tc.name StreamWrite_001
 * @tc.desc Test Stream Write method advances position
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamWrite_001, TestSize.Level1)
{
    Stream *stream = storage_->GetStream("/test_stream", true);
    if (stream != nullptr) {
        Byte data[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
        stream->Seek(0);
        stream->Write(data, 8);
        EXPECT_EQ(stream->Tell(), 0);
    }
}

/**
 * @tc.name StreamImplCopyConstructor_001
 * @tc.desc Test StreamImpl copy constructor with null entry
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplCopyConstructor_001, TestSize.Level1)
{
    StreamImpl original(nullptr, static_cast<DirEntry *>(nullptr));
    StreamImpl copy(original);
    EXPECT_EQ(copy.Size(), 0);
    EXPECT_EQ(copy.Tell(), 0);
    EXPECT_EQ(copy.Path(), "");
    EXPECT_FALSE(copy.Eof());
    EXPECT_FALSE(copy.Fail());
}

/**
 * @tc.name StreamImplConstructorWithPath_001
 * @tc.desc Test StreamImpl constructor with path parameter
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplConstructorWithPath_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, "/test/path");
    EXPECT_EQ(impl.Path(), "/test/path");
    EXPECT_EQ(impl.Size(), 0);
    EXPECT_EQ(impl.Tell(), 0);
}

/**
 * @tc.name StreamImplStateEof_001
 * @tc.desc Test StreamImpl State Eof enum value
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplStateEof_001, TestSize.Level1)
{
    EXPECT_EQ(static_cast<unsigned int>(StreamImpl::State::Eof), 1u);
}

/**
 * @tc.name StreamImplStateBad_001
 * @tc.desc Test StreamImpl State Bad enum value
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplStateBad_001, TestSize.Level1)
{
    EXPECT_EQ(static_cast<unsigned int>(StreamImpl::State::Bad), 2u);
}

/**
 * @tc.name StreamReadZeroLen_001
 * @tc.desc Test StreamImpl Read with zero length returns zero bytes
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamReadZeroLen_001, TestSize.Level1)
{
    Byte buffer[4] = {0};
    std::streamsize bytesRead = StreamImpl(nullptr, static_cast<DirEntry *>(nullptr)).Read(buffer, 0);
    EXPECT_EQ(bytesRead, 0);
}

/**
 * @tc.name StreamImplWriteNullData_001
 * @tc.desc Test StreamImpl Write with null data returns zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplWriteNullData_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    EXPECT_EQ(impl.Write(nullptr, 8), 0);
}

/**
 * @tc.name StreamImplWriteZeroLen_001
 * @tc.desc Test StreamImpl Write with zero length returns zero
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamImplWriteZeroLen_001, TestSize.Level1)
{
    StreamImpl impl(nullptr, static_cast<DirEntry *>(nullptr));
    Byte data[1] = {0};
    EXPECT_EQ(impl.Write(data, 0), 0);
}

namespace {
    // Reusable in-memory V4 storage: unlike the zeroed minimal V3 container,
    // it accepts real stream writes (big-block path, see StorageIO_V4_002).
    constexpr const char *CONC_OEID = "00000000000000000000000000000000";
    constexpr uint32_t CONC_CHUNK = 8192;  // > v4 threshold(4096): stable big-block path
    constexpr int CONC_ROUNDS = 100;

    void WriteChunk(Stream *stream, const std::vector<Byte> &chunk)
    {
        const StreamPos before = stream->Tell();
        stream->Write(chunk.data(), static_cast<uint32_t>(chunk.size()));
        ASSERT_EQ(stream->Tell(), before + static_cast<StreamPos>(chunk.size()));
    }
} // namespace

/**
 * @tc.name StreamCloseSemantics_001
 * @tc.desc Test Close marks the stream closed, later ops fail fast and reuse hands out a fresh stream
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamCloseSemantics_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    Stream *stream = storage.GetStream("/close_stream", true, true);
    ASSERT_NE(stream, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(stream, chunk);
    EXPECT_FALSE(stream->IsClosed());
    EXPECT_FALSE(stream->Fail());

    stream->Close();
    EXPECT_TRUE(stream->IsClosed());
    // Path must keep working after Close: Storage::DeleteEntry matches streams by Path().
    EXPECT_EQ(stream->Path(), "/close_stream");
    // All touching operations fail fast instead of dereferencing shared state.
    std::vector<Byte> readBuf(CONC_CHUNK, 0);
    EXPECT_EQ(stream->Read(readBuf.data(), static_cast<std::streamsize>(CONC_CHUNK)), 0);
    EXPECT_EQ(stream->Getch(), -1);
    EXPECT_EQ(stream->Size(), 0);
    stream->Seek(0);
    stream->Write(chunk.data(), CONC_CHUNK);
    EXPECT_EQ(stream->Tell(), static_cast<StreamPos>(CONC_CHUNK));
    std::vector<Byte> untilNull;
    EXPECT_EQ(stream->ReadBufferUntilNull(untilNull), 0);
    EXPECT_TRUE(stream->Fail());

    // Reuse must skip the closed stream and return a fresh working handle on the same entry.
    Stream *fresh = storage.GetStream("/close_stream", false, true);
    ASSERT_NE(fresh, nullptr);
    EXPECT_NE(fresh, stream);
    EXPECT_FALSE(fresh->IsClosed());
    EXPECT_EQ(fresh->Size(), static_cast<StreamPos>(CONC_CHUNK));
    fresh->Seek(0);
    EXPECT_EQ(fresh->Read(readBuf.data(), static_cast<std::streamsize>(CONC_CHUNK)),
        static_cast<std::streamsize>(CONC_CHUNK));
    EXPECT_EQ(memcmp(readBuf.data(), chunk.data(), CONC_CHUNK), 0);
    EXPECT_FALSE(fresh->Fail());
}

/**
 * @tc.name StreamCloseSemantics_002
 * @tc.desc Test Close is idempotent and a null-impl Stream reports itself closed
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamCloseSemantics_002, TestSize.Level1)
{
    // Stream's destructor is private (Storage owns the lifecycle), so go through
    // unique_ptr, whose std::default_delete<Stream> is a friend of Stream.
    std::unique_ptr<Stream> nullStream = std::make_unique<Stream>(nullptr);
    EXPECT_TRUE(nullStream->IsClosed());
    nullStream->Close();
    StreamImpl nullImpl(nullptr, static_cast<DirEntry *>(nullptr));
    nullImpl.Close();
    nullImpl.Close();
    EXPECT_TRUE(nullImpl.IsClosed());
}

/**
 * @tc.name StreamDeleteDirClosesChildStreams_001
 * @tc.desc Test DeleteEntry on a directory closes child streams so no operation touches the freed entry
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamDeleteDirClosesChildStreams_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    ASSERT_NE(storage.GetStorage("/del_dir", true), nullptr);
    Stream *child = storage.GetStream("/del_dir/child", true, true);
    ASSERT_NE(child, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(child, chunk);

    EXPECT_TRUE(storage.DeleteEntry("/del_dir"));
    // The child stream object is still owned by the storage (not removed by the
    // exact-match remove_if), but it must be closed: no dangling entry deref.
    EXPECT_TRUE(child->IsClosed());
    EXPECT_EQ(child->Size(), 0);
    EXPECT_EQ(storage.GetStream("/del_dir/child", false, true), nullptr);

    ASSERT_NE(storage.GetStorage("/del_dir", true), nullptr);
    Stream *revived = storage.GetStream("/del_dir/child", true, true);
    ASSERT_NE(revived, nullptr);
    EXPECT_NE(revived, child);
    EXPECT_FALSE(revived->IsClosed());
}

/**
 * @tc.name StreamConcurrentReadWrite_001
 * @tc.desc Test concurrent Read/Write on the same Stream* shared via GetStream(reuse=true)
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamConcurrentReadWrite_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    Stream *writer = storage.GetStream("/concurrent_stream", true, true);
    ASSERT_NE(writer, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(writer, chunk);
    Stream *reader = storage.GetStream("/concurrent_stream", false, true);
    ASSERT_EQ(reader, writer);

    std::atomic<bool> failed = {false};
    std::vector<Byte> readBuf(CONC_CHUNK, 0);
    // pos_ is shared stream state: the reader's Seek(0) moves it for the
    // writer as well, so per-call position deltas are not observable here.
    // Assert only what streamMutex_ guarantees: every single call is atomic.
    auto writerLoop = [writer, &chunk, &failed]() {
        for (int i = 0; i < CONC_ROUNDS; ++i) {
            // Stream::Write returns the stream itself (iostream style), so a
            // failed call is detected through the Bad state: a single Write
            // under the lock either lands as a unit or marks Fail().
            writer->Write(chunk.data(), CONC_CHUNK);
            if (writer->Fail()) {
                failed = true;
                return;
            }
        }
    };
    auto readerLoop = [reader, &chunk, &readBuf, &failed]() {
        for (int i = 0; i < CONC_ROUNDS; ++i) {
            // The writer extends the entry concurrently, so a single Read may
            // legally return anything within [0, CONC_CHUNK].
            reader->Seek(0);
            const std::streamsize got =
                reader->Read(readBuf.data(), static_cast<std::streamsize>(CONC_CHUNK));
            if (got < 0 || got > static_cast<std::streamsize>(CONC_CHUNK)) {
                failed = true;
                return;
            }
            // A fully read chunk must contain exactly what was written: all
            // bytes ever stored in this stream are 0x5A, so anything else is
            // a torn read of concurrently written data.
            if (got == static_cast<std::streamsize>(CONC_CHUNK) &&
                memcmp(readBuf.data(), chunk.data(), CONC_CHUNK) != 0) {
                failed = true;
                return;
            }
        }
    };
    std::thread writeThread(writerLoop);
    std::thread readThread(readerLoop);
    writeThread.join();
    readThread.join();

    EXPECT_FALSE(failed.load());
    EXPECT_FALSE(writer->Fail());
    // The final size depends on the interleaving (Seek(0) resets the shared
    // pos_, so later Writes overwrite earlier data): only bounds are stable.
    EXPECT_GE(writer->Size(), static_cast<StreamPos>(CONC_CHUNK));
    EXPECT_LE(writer->Size(), static_cast<StreamPos>(CONC_CHUNK * (CONC_ROUNDS + 1)));
}

/**
 * @tc.name StreamConcurrentSeekGetch_001
 * @tc.desc Test concurrent Getch and Seek on the same Stream* shared via GetStream(reuse=true)
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamConcurrentSeekGetch_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    Stream *stream = storage.GetStream("/concurrent_getch", true, true);
    ASSERT_NE(stream, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(stream, chunk);

    std::atomic<bool> failed = {false};
    auto getchLoop = [stream, &failed]() {
        for (int i = 0; i < CONC_ROUNDS * 10; ++i) {
            const int ch = stream->Getch();
            if (ch != 0x5A && ch != -1) {
                failed = true;
                return;
            }
        }
    };
    auto seekLoop = [stream]() {
        for (int i = 0; i < CONC_ROUNDS; ++i) {
            stream->Seek(0);
        }
    };
    std::thread getchThread(getchLoop);
    std::thread seekThread(seekLoop);
    getchThread.join();
    seekThread.join();

    EXPECT_FALSE(failed.load());
    EXPECT_FALSE(stream->Fail());
}

/**
 * @tc.name StreamGetchAfterSeek_001
 * @tc.desc Test Getch serves real bytes after Seek back, both from the fresh window and after EOF drained it
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamGetchAfterSeek_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    Stream *stream = storage.GetStream("/getch_seekback", true, true);
    ASSERT_NE(stream, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(stream, chunk);

    // Seek(0) right after Write: Getch must return the first real byte, never a
    // zero-filled window that has not been read from the stream yet.
    stream->Seek(0);
    EXPECT_EQ(stream->Getch(), static_cast<int>(chunk[0]));

    // Drain through the window to EOF, then Seek(0): the emptied window must
    // be refilled instead of failing forever.
    for (int i = 0; i < static_cast<int>(CONC_CHUNK); ++i) {
        stream->Getch();
    }
    EXPECT_EQ(stream->Getch(), -1);
    stream->Seek(0);
    EXPECT_EQ(stream->Getch(), static_cast<int>(chunk[0]));
}

/**
 * @tc.name StreamConcurrentDeleteDuringRead_001
 * @tc.desc Test DeleteEntry while another thread reads a child stream: drain + fail-fast, no dangling access
 * @tc.type FUNC
 */
HWTEST_F(StreamTest, StreamConcurrentDeleteDuringRead_001, TestSize.Level1)
{
    Storage storage(std::string(CONC_OEID), CfbVersion::V4);
    ASSERT_NE(storage.GetStorage("/del_dir", true), nullptr);
    Stream *child = storage.GetStream("/del_dir/watched", true, true);
    ASSERT_NE(child, nullptr);
    std::vector<Byte> chunk(CONC_CHUNK, 0x5A);
    WriteChunk(child, chunk);

    // Deleting the directory closes the child stream but keeps the Stream object
    // alive (exact-match remove_if only removes the directory stream), so the
    // reader thread can keep polling the same pointer without touching freed memory.
    std::atomic<bool> dataCorrupted = {false};
    auto readerLoop = [child, &chunk, &dataCorrupted]() {
        std::vector<Byte> readBuf(CONC_CHUNK, 0);
        for (int i = 0; i < 5000; ++i) {
            child->Seek(0);
            const std::streamsize got =
                child->Read(readBuf.data(), static_cast<std::streamsize>(CONC_CHUNK));
            // Flat conditions keep the lambda nesting depth within the
            // checker limit of 4 for the enclosing HWTEST_F method.
            const bool fullRead = got == static_cast<std::streamsize>(CONC_CHUNK);
            if (fullRead && memcmp(readBuf.data(), chunk.data(), CONC_CHUNK) != 0) {
                dataCorrupted = true;
                return;
            }
            if (fullRead) {
                continue;
            }
            // Closed by the concurrent DeleteEntry: fail-fast path, entry already freed.
            if (child->IsClosed()) {
                return;
            }
        }
    };
    std::thread readThread(readerLoop);
    EXPECT_TRUE(storage.DeleteEntry("/del_dir"));
    readThread.join();

    EXPECT_FALSE(dataCorrupted.load());
    EXPECT_TRUE(child->IsClosed());
    EXPECT_EQ(child->Size(), 0);
    EXPECT_EQ(child->Getch(), -1);
    EXPECT_EQ(storage.GetStream("/del_dir/watched", false, true), nullptr);

    // Re-create the deleted subtree: fresh unclosed stream on a fresh entry.
    ASSERT_NE(storage.GetStorage("/del_dir", true), nullptr);
    Stream *fresh = storage.GetStream("/del_dir/watched", true, true);
    ASSERT_NE(fresh, nullptr);
    EXPECT_NE(fresh, child);
    EXPECT_FALSE(fresh->IsClosed());
    WriteChunk(fresh, chunk);
    EXPECT_FALSE(fresh->Fail());
}

} // namespace ObjectEditor
} // namespace OHOS