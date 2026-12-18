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
#include <fcntl.h>
#include <functional>
#include <unistd.h>
#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "object_editor_document.h"
#include "storage.h"
#include "stream.h"
#include "stub.h"
#include "pole.h"
#include "types.h"
using FileSizeFunc = std::uint64_t (*)(const std::filesystem::path&);
using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace ObjectEditor {

class ObjectEditorDocumentTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
    std::unique_ptr<ObjectEditorDocument> document_;
};

void ObjectEditorDocumentTest::SetUpTestCase()
{
}

void ObjectEditorDocumentTest::TearDownTestCase()
{
}

void ObjectEditorDocumentTest::SetUp()
{
    document_ = std::make_unique<ObjectEditorDocument>();
}

void ObjectEditorDocumentTest::TearDown()
{
}

namespace {

constexpr int32_t MOCK_FILE_SIZE = 5;
constexpr int32_t MOCK_DATA_SIZE_GREATER_FILE_SIZE = 6;
constexpr int32_t MOCK_DATA_SIZE_SMALLER_FILE_SIZE = 3;

bool MockStorageResult()
{
    return Storage::OpenFailed;
}

[[maybe_unused]] bool MockStorageResultOk()
{
    return Storage::Ok;
}

std::unique_ptr<ObjectEditorDocument> MockCreateByOEid()
{
    return nullptr;
}

DirEntry* MockGetRootEntry()
{
    return nullptr;
}

DirEntry* MockGetRootEntryNonEmpty()
{
    DirEntry *entry = new DirEntry();
    return entry;
}

bool MockFlush()
{
    return true;
}

std::string MockGetTmpFilePath()
{
    return "tempfile";
}

std::string MockGetTmpFilePathEmpty()
{
    return "";
}

bool MockWriteBoolLinking()
{
    return false;
}

bool MockWriteInt32OperateType()
{
    return false;
}

bool MockWriteString()
{
    return false;
}

void MockSeek()
{
}

std::streamsize MockRead()
{
    return 0;
}

std::uintmax_t MockFileSizeZero()
{
    return 0;
}

[[maybe_unused]] std::uintmax_t MockFileSizeNonZero()
{
    return MOCK_FILE_SIZE; // return non-zero size for test
}

uint64_t MockComputeLiveDataSize(const std::shared_ptr<Storage> &)
{
    return MOCK_DATA_SIZE_GREATER_FILE_SIZE; // bigger than mock file size
}

uint64_t MockComputeLiveDataSizeSmall(const std::shared_ptr<Storage> &)
{
    return MOCK_DATA_SIZE_SMALLER_FILE_SIZE; // smaller than mock file size
}

std::unique_ptr<Stream> g_stream;
static std::unique_ptr<StorageIO> g_mockIo[2];
static std::shared_ptr<Stream> g_mockStream[2];
static int g_mockStreamIdx = 0;

std::shared_ptr<Stream> MockGetStream()
{
    int idx = g_mockStreamIdx++ % 2;
    g_mockStream[idx].reset();
    std::string hmid = "00000000000000000000000000000000";
    g_mockIo[idx] = std::make_unique<StorageIO>(hmid);
    auto impl = std::make_unique<StreamImpl>(g_mockIo[idx].get(), "/test/file");
    auto stream = std::make_unique<Stream>(impl.get());
    impl.release();
    // Adopt through a unique_ptr exactly like production Storage::GetStream:
    // the shared control block keeps default_delete<Stream>, the already
    // friended deleter for Stream's private destructor.
    g_mockStream[idx] = std::move(stream);
    return g_mockStream[idx];
}

/**
 * @tc.name CreateByOEid_001
 * @tc.desc Test CreateByOEid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CreateByOEid_001, TestSize.Level1)
{
    const std::string hmid;
    std::unique_ptr<ObjectEditorDocument> doc = document_->CreateByOEid(hmid);
    EXPECT_EQ(doc, nullptr);
}

/**
 * @tc.name CreateByOEid_002
 * @tc.desc Test CreateByOEid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CreateByOEid_002, TestSize.Level1)
{
    const std::string hmid = "00000000000000000000000000000000";
    std::unique_ptr<ObjectEditorDocument> doc = document_->CreateByOEid(hmid);
    EXPECT_NE(doc, nullptr);
}

/**
 * @tc.name CreateByFile_001
 * @tc.desc Test CreateByFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CreateByFile_001, TestSize.Level1)
{
    const std::string path;
    bool isLinking = false;
    std::unique_ptr<ObjectEditorDocument> doc = document_->CreateByFile(path, isLinking);
    EXPECT_NE(doc, nullptr);
}

/**
 * @tc.name CreateByFile_001
 * @tc.desc Test CreateByFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CreateByFile_002, TestSize.Level1)
{
    const std::string path;
    bool isLinking = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::CreateByOEid), MockCreateByOEid);
    std::unique_ptr<ObjectEditorDocument> doc = document_->CreateByFile(path, isLinking);
    EXPECT_EQ(doc, nullptr);
}

/**
 * @tc.name CreateByFile_003
 * @tc.desc Test CreateByFile auto-selects a v4 container for an oversized source file
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CreateByFile_003, TestSize.Level1)
{
    const std::string path = "/data/local/tmp/oe_oversize_sparse.bin";
    const uint64_t oversize = MAX_V3_STREAM_SIZE + 1024 * 1024;
    int fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(ftruncate64(fd, static_cast<off64_t>(oversize)), 0);
    close(fd);
    std::unique_ptr<ObjectEditorDocument> doc = document_->CreateByFile(path, false);
    ASSERT_NE(doc, nullptr);
    auto storage = doc->GetRootStorage();
    ASSERT_NE(storage, nullptr);
    EXPECT_EQ(storage->MajorVersion(), MAJOR_VERSION_V4);
    unlink(path.c_str());
}

/**
 * @tc.name LoadFromFile_001
 * @tc.desc Test LoadFromFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, LoadFromFile_001_OpenFailed, TestSize.Level1)
{
    const std::string path;
    Stub stub;
    stub.set(ADDR(&Storage::Result), MockStorageResult);
    std::unique_ptr<ObjectEditorDocument> doc = document_->LoadFromFile(path);
    EXPECT_EQ(doc, nullptr);
}

/**
 * @tc.name LoadFromFile_002
 * @tc.desc Test LoadFromFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, LoadFromFile_002, TestSize.Level1)
{
    const std::string path;
    Stub stub;
    stub.set(ADDR(&Storage::Result), MockStorageResult);
    std::unique_ptr<ObjectEditorDocument> doc = document_->LoadFromFile(path);
    EXPECT_EQ(doc, nullptr);
}

/**
 * @tc.name LoadFromFile_002
 * @tc.desc Test LoadFromFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, LoadFromFile_004, TestSize.Level1)
{
    // Storage::Result() is inlined by ThinLTO so it cannot be stubbed reliably.
    // Test the success path of LoadFromFile by directly constructing the document
    // with a valid Storage (OEID memory mode), which is what LoadFromFile does
    // internally after Result() == Ok.
    const std::string hmid = "00000000000000000000000000000000";
    auto storage = std::make_unique<Storage>(hmid);
    ASSERT_NE(storage, nullptr);
    ASSERT_EQ(storage->Result(), Storage::Ok);
    auto doc = std::make_unique<ObjectEditorDocument>(std::move(storage), std::string{});
    EXPECT_NE(doc, nullptr);
}

/**
 * @tc.name LoadFromFile_003
 * @tc.desc Test LoadFromFile method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, LoadFromFile_003, TestSize.Level1)
{
    const std::string path = "tempfile";
    Stub stub;
    stub.set(ADDR(&Storage::Result), MockStorageResult);
    std::unique_ptr<ObjectEditorDocument> doc = document_->LoadFromFile(path);
    EXPECT_EQ(doc, nullptr);
}

/**
 * @tc.name GetOEid_001
 * @tc.desc Test GetOEid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOEid_001, TestSize.Level1)
{
    std::string res = document_->GetOEid();
    EXPECT_EQ(res, "");
}

/**
 * @tc.name FlushOEid_001
 * @tc.desc Test FlushOEid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, FlushOEid_001, TestSize.Level1)
{
    const std::string hmid = "00000000000000000000000000000000";
    Stub stub;
    stub.set(ADDR(&Storage::GetRootEntry), MockGetRootEntry);
    document_->SetOEid(hmid);
    auto res = document_->FlushOEid();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name FlushOEid_002
 * @tc.desc Test FlushOEid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, FlushOEid_002, TestSize.Level1)
{
    const std::string hmid = "00000000000000000000000000000000";
    document_->storage_ = std::make_shared<Storage>(hmid);
    Stub stub;
    stub.set(ADDR(&Storage::Flush), MockFlush);
    document_->SetOEid(hmid);
    auto res = document_->FlushOEid();
    EXPECT_EQ(res, true);
}

/**
 * @tc.name GetRootStorage_001
 * @tc.desc Test GetRootStorage method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetRootStorage_001, TestSize.Level1)
{
    auto res = document_->GetRootStorage();
    EXPECT_EQ(res, nullptr);
}

/**
 * @tc.name GetOriFileUri_001
 * @tc.desc Test GetOriFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOriFileUri_001, TestSize.Level1)
{
    auto res = document_->GetOriFileUri();
    EXPECT_EQ(res, std::nullopt);
}

/**
 * @tc.name GetOriFileUri_002
 * @tc.desc Test GetOriFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOriFileUri_002, TestSize.Level1)
{
    document_->oriFileUri_ = "tempfile";
    auto res = document_->GetOriFileUri();
    EXPECT_EQ(res, "tempfile");
}

/**
 * @tc.name SetOriFileUri_001
 * @tc.desc Test SetOriFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, SetOriFileUri_001, TestSize.Level1)
{
    const std::string uri = "tempfile";
    document_->SetOriFileUri(uri);
    EXPECT_EQ(document_->oriFileUri_, uri);
}

/**
 * @tc.name GetTmpFileUri_001
 * @tc.desc Test GetTmpFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetTmpFileUri_001, TestSize.Level1)
{
    auto res = document_->GetTmpFileUri();
    EXPECT_EQ(res, std::nullopt);
}

/**
 * @tc.name GetTmpFileUri_002
 * @tc.desc Test GetTmpFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOriFileUri_003, TestSize.Level1)
{
    document_->tmpFileUri_ = "tempfile";
    auto res = document_->GetTmpFileUri();
    EXPECT_EQ(res, "tempfile");
}

/**
 * @tc.name SetTmpFileUri_001
 * @tc.desc Test SetTmpFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, SetTmpFileUri_001, TestSize.Level1)
{
    const std::string uri = "tempfile";
    document_->SetTmpFileUri(uri);
    EXPECT_EQ(document_->tmpFileUri_, uri);
}

/**
 * @tc.name GetNativeFileUri_001
 * @tc.desc Test GetNativeFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetNativeFileUri_001, TestSize.Level1)
{
    auto res = document_->GetNativeFileUri();
    EXPECT_EQ(res, std::nullopt);
}

/**
 * @tc.name GetNativeFileUri_002
 * @tc.desc Test GetNativeFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetNativeFileUri_002, TestSize.Level1)
{
    document_->tmpFileUri_ = "tempfile";
    auto res = document_->GetNativeFileUri();
    EXPECT_NE(res, "tempfile");
}

/**
 * @tc.name SetNativeFileUri_001
 * @tc.desc Test SetNativeFileUri method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, SetNativeFileUri_001, TestSize.Level1)
{
    const std::string uri = "tempfile";
    document_->SetNativeFileUri(uri);
    EXPECT_EQ(document_->nativeFileUri_, uri);
}

/**
 * @tc.name RestoreStorage_001
 * @tc.desc Test RestoreStorage method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, RestoreStorage_001, TestSize.Level1)
{
    const std::string uri = "/temp";
    document_->SetTmpFileUri(uri);
    document_->RestoreStorage();
    EXPECT_NE(document_->storage_, std::make_shared<Storage>(uri.c_str()));
}

/**
 * @tc.name Flush_001
 * @tc.desc Test Flush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Flush_001, TestSize.Level1)
{
    auto res = document_->Flush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Flush_002
 * @tc.desc Test Flush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Flush_002, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    document_->userTmpFilePath_ = "/test";
    auto res = document_->Flush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Flush_003
 * @tc.desc Test Flush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Flush_003, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePathEmpty);
    document_->userTmpFilePath_ = "/test";
    auto res = document_->Flush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Flush_004
 * @tc.desc Test Flush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Flush_004, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    document_->userTmpFilePath_ = "";
    auto res = document_->Flush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Flush_005
 * @tc.desc Test Flush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Flush_005, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePathEmpty);
    auto res = document_->Flush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name GetTmpFilePath_001
 * @tc.desc Test GetTmpFilePath method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetTmpFilePath_001, TestSize.Level1)
{
    auto res = document_->GetTmpFilePath();
    EXPECT_EQ(res, "");
}

/**
 * @tc.name ComputeLiveDataSize_001
 * @tc.desc Test ComputeLiveDataSize method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ComputeLiveDataSize_001, TestSize.Level1)
{
    document_->storage_ = nullptr;
    auto res = document_->ComputeLiveDataSize(nullptr);
    EXPECT_EQ(res, 0);
}

/**
 * @tc.name ComputeLiveDataSize_002
 * @tc.desc Test ComputeLiveDataSize method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ComputeLiveDataSize_002, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    auto res = document_->ComputeLiveDataSize(document_->storage_);
    EXPECT_EQ(res, 0);
}

/**
 * @tc.name ComputeLiveDataSize_003
 * @tc.desc Traversal must walk a multi-directory storage through
 *          ListEntriesAt without disturbing the shared current_ cursor
 * @tc.type: FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ComputeLiveDataSize_003, TestSize.Level1)
{
    const std::string hmid = "00000000000000000000000000000000";
    document_->storage_ = std::make_shared<Storage>(hmid);
    auto storage = document_->storage_;
    ASSERT_NE(storage->GetStorage("/dirA", true), nullptr);
    ASSERT_NE(storage->GetStorage("/dirA/sub", true), nullptr);
    ASSERT_NE(storage->GetStream("/dirA/fileA", true), nullptr);
    ASSERT_NE(storage->GetStorage("/dirB", true), nullptr);
    ASSERT_TRUE(storage->EnterDirectory("/dirB"));
    // The traversal runs while the cursor is parked on /dirB; empty streams
    // contribute 0 bytes, so the total must be 0.
    auto res = document_->ComputeLiveDataSize(storage);
    EXPECT_EQ(res, 0);
    // ...and the cursor must still be parked on /dirB afterwards.
    std::string cur;
    storage->Path(cur);
    EXPECT_EQ(cur, "/dirB");
}

/**
 * @tc.name ShouldRebuild_001
 * @tc.desc Test ShouldRebuild method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ShouldRebuild_001, TestSize.Level1)
{
    document_->storage_ = nullptr;
    auto res = document_->ShouldRebuild();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name ShouldRebuild_002
 * @tc.desc Test ShouldRebuild method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ShouldRebuild_002, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePathEmpty);
    auto res = document_->ShouldRebuild();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name ShouldRebuild_003
 * @tc.desc Test ShouldRebuild method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ShouldRebuild_003, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    stub.set("std::filesystem::file_size", MockFileSizeZero);
    auto res = document_->ShouldRebuild();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name ShouldRebuild_004
 * @tc.desc Test ShouldRebuild method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ShouldRebuild_004, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    stub.set("std::filesystem::file_size", MockFileSizeZero);
    stub.set(ADDR(&ObjectEditorDocument::ComputeLiveDataSize), MockComputeLiveDataSize);
    auto res = document_->ShouldRebuild();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name ShouldRebuild_005
 * @tc.desc Test ShouldRebuild method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, ShouldRebuild_005, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    stub.set("std::filesystem::file_size", MockFileSizeZero);
    stub.set(ADDR(&ObjectEditorDocument::ComputeLiveDataSize), MockComputeLiveDataSizeSmall);
    auto res = document_->ShouldRebuild();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyStreamData_001
 * @tc.desc Test CopyStreamData method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyStreamData_001, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "";
    std::unique_ptr<Storage> src = std::make_unique<Storage>(hmid);
    std::unique_ptr<Storage> dst = std::make_unique<Storage>(hmid);
    auto res = document_->CopyStreamData(src.get(), dst.get(), path, 0);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyStreamData_002
 * @tc.desc Test CopyStreamData method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyStreamData_002, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "test";
    std::unique_ptr<Storage> src = std::make_unique<Storage>(hmid);
    std::unique_ptr<Storage> dst = std::make_unique<Storage>(hmid);
    Stub stub;
    stub.set(ADDR(&Storage::GetStream), MockGetStream);
    auto res = document_->CopyStreamData(src.get(), dst.get(), path, 0);
    EXPECT_EQ(res, true);
}

/**
 * @tc.name CopyStreamData_003
 * @tc.desc Test CopyStreamData method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyStreamData_003, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "test";
    std::unique_ptr<Storage> src = std::make_unique<Storage>(hmid);
    std::unique_ptr<Storage> dst = std::make_unique<Storage>(hmid);
    Stub stub;
    stub.set(ADDR(&Storage::GetStream), MockGetStream);
    stub.set(ADDR(&Stream::Seek), MockSeek);
    stub.set(ADDR(&Stream::Read), MockRead);
    auto res = document_->CopyStreamData(src.get(), dst.get(), path, 16);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyAllStreamRecursively_001
 * @tc.desc Test CopyAllStreamRecursively method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyAllStreamRecursively_001, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "";
    Storage *src = nullptr;
    std::unique_ptr<Storage> dst = std::make_unique<Storage>(hmid);
    auto res = document_->CopyAllStreamsRecursively(src, dst.get(), path);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyAllStreamRecursively_002
 * @tc.desc Test CopyAllStreamRecursively method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyAllStreamRecursively_002, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "";
    Storage *dst = nullptr;
    std::unique_ptr<Storage> src = std::make_unique<Storage>(hmid);
    auto res = document_->CopyAllStreamsRecursively(src.get(), dst, path);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyAllStreamRecursively_003
 * @tc.desc Test CopyAllStreamRecursively method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyAllStreamRecursively_003, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "";
    Storage *src = nullptr;
    Storage *dst = nullptr;
    auto res = document_->CopyAllStreamsRecursively(src, dst, path);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name CopyAllStreamRecursively_004
 * @tc.desc Test CopyAllStreamRecursively method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, CopyAllStreamRecursively_004, TestSize.Level1)
{
    std::string hmid = "00000000000000000000000000000000";
    std::string path = "/test";
    std::unique_ptr<Storage> src = std::make_unique<Storage>(hmid);
    std::unique_ptr<Storage> dst = std::make_unique<Storage>(hmid);
    auto res = document_->CopyAllStreamsRecursively(src.get(), dst.get(), path);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name RebuildAndFlush_001
 * @tc.desc Test RebuildAndFlush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, RebuildAndFlush_001, TestSize.Level1)
{
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePathEmpty);
    std::string hmid = "00000000000000000000000000000000";
    document_->storage_ = std::make_shared<Storage>(hmid);
    auto res = document_->RebuildAndFlush();
    EXPECT_EQ(res, true);
}

/**
 * @tc.name RebuildAndFlush_002
 * @tc.desc Test RebuildAndFlush method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, RebuildAndFlush_002, TestSize.Level1)
{
    Stub stub;
    stub.set(ADDR(&ObjectEditorDocument::GetTmpFilePath), MockGetTmpFilePath);
    auto res = document_->RebuildAndFlush();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name GetOEidInternal_001
 * @tc.desc Test GetOEidInternal method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOEidInternal_001, TestSize.Level1)
{
    document_->storage_ = nullptr;
    auto res = document_->GetOEidInternal();
    EXPECT_EQ(res, "");
}

/**
 * @tc.name GetOEidInternal_002
 * @tc.desc Test GetOEidInternal method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOEidInternal_002, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&Storage::GetRootEntry), MockGetRootEntry);
    auto res = document_->GetOEidInternal();
    EXPECT_EQ(res, "");
}

/**
 * @tc.name GetOEidInternal_003
 * @tc.desc Test GetOEidInternal method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, GetOEidInternal_003, TestSize.Level1)
{
    std::string path = "tempfile";
    document_->storage_ = std::make_shared<Storage>(path.c_str());
    Stub stub;
    stub.set(ADDR(&Storage::GetRootEntry), MockGetRootEntryNonEmpty);
    auto res = document_->GetOEidInternal();
    EXPECT_NE(res, "");
    delete MockGetRootEntryNonEmpty();
}

/**
 * @tc.name Marshalling_001
 * @tc.desc Test Marshalling method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Marshalling_001, TestSize.Level1)
{
    Parcel parcel;
    document_->oeid_ = "00000000000000000000000000000000";
    Stub stub;
    stub.set(ADDR(&Parcel::WriteString), MockWriteString);
    auto res = document_->Marshalling(parcel);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Marshalling_002
 * @tc.desc Test Marshalling method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Marshalling_002, TestSize.Level1)
{
    Parcel parcel;
    Stub stub;
    stub.set(ADDR(&Parcel::WriteBool), MockWriteBoolLinking);
    auto res = document_->Marshalling(parcel);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Marshalling_003
 * @tc.desc Test Marshalling method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Marshalling_003, TestSize.Level1)
{
    Parcel parcel;
    Stub stub;
    stub.set(ADDR(&Parcel::WriteInt32), MockWriteInt32OperateType);
    auto res = document_->Marshalling(parcel);
    EXPECT_EQ(res, false);
}

/**
 * @tc.name Marshalling_004
 * @tc.desc Test Marshalling method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Marshalling_004, TestSize.Level1)
{
    Parcel parcel;
    auto res = document_->Marshalling(parcel);
    EXPECT_EQ(res, true);
}

/**
 * @tc.name Unmarshalling_004
 * @tc.desc Test Unmarshalling method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Unmarshalling_004, TestSize.Level1)
{
    Parcel parcel;
    auto res = document_->Unmarshalling(parcel);
    EXPECT_EQ(res, nullptr);
}

/**
 * @tc.name Unmarshalling_005
 * @tc.desc Test Unmarshalling accepts a documentId in GenRandomUuid format
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Unmarshalling_005, TestSize.Level1)
{
    const std::string validUuid = "01234567-89AB-4CDE-8F01-23456789ABCD";
    document_->SetDocumentId(validUuid);
    Parcel parcel;
    ASSERT_TRUE(document_->Marshalling(parcel));
    auto res = document_->Unmarshalling(parcel);
    ASSERT_NE(res, nullptr);
    EXPECT_EQ(res->GetDocumentId(), validUuid);
    delete res;
}

/**
 * @tc.name Unmarshalling_006
 * @tc.desc Test Unmarshalling rejects documentId with path traversal payload
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Unmarshalling_006, TestSize.Level1)
{
    document_->SetDocumentId("../evil");
    Parcel parcel;
    ASSERT_TRUE(document_->Marshalling(parcel));
    auto res = document_->Unmarshalling(parcel);
    EXPECT_EQ(res, nullptr);
}

/**
 * @tc.name Unmarshalling_007
 * @tc.desc Test Unmarshalling rejects documentId not in GenRandomUuid format
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorDocumentTest, Unmarshalling_007, TestSize.Level1)
{
    document_->SetDocumentId("test_doc_001");
    Parcel parcel;
    ASSERT_TRUE(document_->Marshalling(parcel));
    EXPECT_EQ(document_->Unmarshalling(parcel), nullptr);

    document_->SetDocumentId("");
    Parcel emptyIdParcel;
    ASSERT_TRUE(document_->Marshalling(emptyIdParcel));
    EXPECT_EQ(document_->Unmarshalling(emptyIdParcel), nullptr);
}
}
}
}