// PS5 File Explorer - host tests for the POSIX filesystem layer.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fs/explorer_fs.hpp"
#include <gtest/gtest.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
using namespace hui::fsx;

std::string read_text(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
        return {};
    std::string data;
    char buffer[4096];
    for (;;)
    {
        const std::size_t got = std::fread(buffer, 1, sizeof(buffer), file);
        if (got == 0)
            break;
        data.append(buffer, got);
    }
    std::fclose(file);
    return data;
}

void write_text(const std::string &path, const std::string &text)
{
    std::FILE *file = std::fopen(path.c_str(), "wb");
    ASSERT_NE(file, nullptr);
    std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
}

bool wait_job(Job &job)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!job.finished())
    {
        if (std::chrono::steady_clock::now() > deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
}

class ExplorerFsTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/ps5-explorer-test-XXXXXX";
        const char *created = mkdtemp(pattern);
        ASSERT_NE(created, nullptr);
        root_ = created;
    }
    void TearDown() override
    {
        if (!root_.empty())
        {
            Job job;
            if (job.start(JobType::remove, {root_}, "/"))
                wait_job(job);
        }
    }
    std::string at(const std::string &relative) const { return root_ + "/" + relative; }
    std::string root_;
};

TEST_F(ExplorerFsTest, ListsFoldersFirstAndClassifies)
{
    ASSERT_EQ(mkdir(at("zeta").c_str(), 0755), 0);
    ASSERT_EQ(mkdir(at("Alpha").c_str(), 0755), 0);
    write_text(at("notes.txt"), "bonjour");
    write_text(at("photo.PNG"), "x");
    write_text(at("archive.zip"), "x");
    write_text(at("unknown.xyz"), "x");
    std::vector<Entry> entries;
    std::string error;
    ASSERT_TRUE(list_dir(root_, entries, error)) << error;
    ASSERT_EQ(entries.size(), 6u);
    EXPECT_EQ(entries[0].name, "Alpha");
    EXPECT_EQ(entries[1].name, "zeta");
    EXPECT_TRUE(entries[0].dir);
    EXPECT_EQ(entries[2].name, "archive.zip");
    EXPECT_EQ(entries[2].kind, Kind::archive);
    EXPECT_EQ(entries[3].name, "notes.txt");
    EXPECT_EQ(entries[3].kind, Kind::text);
    EXPECT_EQ(entries[4].name, "photo.PNG");
    EXPECT_EQ(entries[4].kind, Kind::image);
    EXPECT_EQ(entries[5].kind, Kind::other);
    EXPECT_EQ(entries[3].size, 7u);
}

TEST_F(ExplorerFsTest, UniqueNamesAndRename)
{
    write_text(at("file.txt"), "one");
    EXPECT_EQ(unique_destination(root_, "file.txt", false), "file (2).txt");
    write_text(at("file (2).txt"), "two");
    EXPECT_EQ(unique_destination(root_, "file.txt", false), "file (3).txt");
    EXPECT_EQ(unique_destination(root_, "folder", true), "folder");

    std::string out;
    std::string error;
    EXPECT_FALSE(rename_entry(at("file.txt"), "file (2).txt", out, error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(rename_entry(at("file.txt"), "../evil", out, error));
    EXPECT_TRUE(rename_entry(at("file.txt"), "renamed.txt", out, error)) << error;
    EXPECT_EQ(out, at("renamed.txt"));
    EXPECT_FALSE(exists(at("file.txt")));
    EXPECT_EQ(read_text(at("renamed.txt")), "one");
}

TEST_F(ExplorerFsTest, MakesDirectory)
{
    std::string out;
    std::string error;
    ASSERT_TRUE(make_directory(root_, "Nouveau dossier", out, error)) << error;
    EXPECT_EQ(out, at("Nouveau dossier"));
    EXPECT_TRUE(path_is_dir(out));
    EXPECT_FALSE(make_directory(root_, "Nouveau dossier", out, error));
    EXPECT_FALSE(make_directory(root_, "", out, error));
}

TEST_F(ExplorerFsTest, CopiesTreeAndNeverOverwrites)
{
    ASSERT_EQ(mkdir(at("src").c_str(), 0755), 0);
    ASSERT_EQ(mkdir(at("src/sub").c_str(), 0755), 0);
    write_text(at("src/a.txt"), "alpha");
    write_text(at("src/sub/b.bin"), std::string(200000, 'z'));
    ASSERT_EQ(mkdir(at("dst").c_str(), 0755), 0);

    TreeStats stats;
    tree_stats(at("src"), stats);
    EXPECT_EQ(stats.files, 2u);
    EXPECT_EQ(stats.folders, 2u);
    EXPECT_EQ(stats.bytes, 200005u);

    Job job;
    ASSERT_TRUE(job.start(JobType::copy, {at("src")}, at("dst")));
    ASSERT_TRUE(wait_job(job));
    const JobProgress progress = job.snapshot();
    EXPECT_TRUE(progress.done);
    EXPECT_FALSE(progress.failed) << progress.error;
    EXPECT_FALSE(progress.cancelled);
    EXPECT_EQ(progress.bytes_done, 200005u);
    EXPECT_EQ(progress.items_done, 4u);
    EXPECT_EQ(read_text(at("dst/src/a.txt")), "alpha");
    EXPECT_EQ(read_text(at("dst/src/sub/b.bin")), std::string(200000, 'z'));

    // A second copy chooses a free name instead of overwriting.
    Job again;
    ASSERT_TRUE(again.start(JobType::copy, {at("src")}, at("dst")));
    ASSERT_TRUE(wait_job(again));
    EXPECT_FALSE(again.snapshot().failed);
    EXPECT_TRUE(path_is_dir(at("dst/src (2)")));
    EXPECT_EQ(read_text(at("dst/src (2)/a.txt")), "alpha");
}

TEST_F(ExplorerFsTest, RefusesToCopyAFolderInsideItself)
{
    ASSERT_EQ(mkdir(at("src").c_str(), 0755), 0);
    ASSERT_EQ(mkdir(at("src/inner").c_str(), 0755), 0);
    EXPECT_FALSE(destination_problem({at("src")}, false, at("src/inner")).empty());
    EXPECT_FALSE(destination_problem({at("src")}, false, at("src")).empty());
    Job job;
    EXPECT_FALSE(job.start(JobType::copy, {at("src")}, at("src/inner")));
}

TEST_F(ExplorerFsTest, MovesAndRemoves)
{
    ASSERT_EQ(mkdir(at("src").c_str(), 0755), 0);
    write_text(at("src/a.txt"), "hello");
    ASSERT_EQ(mkdir(at("dst").c_str(), 0755), 0);
    EXPECT_FALSE(destination_problem({at("src/a.txt")}, true, at("src")).empty());

    Job move;
    ASSERT_TRUE(move.start(JobType::move, {at("src/a.txt")}, at("dst")));
    ASSERT_TRUE(wait_job(move));
    EXPECT_FALSE(move.snapshot().failed) << move.snapshot().error;
    EXPECT_FALSE(exists(at("src/a.txt")));
    EXPECT_EQ(read_text(at("dst/a.txt")), "hello");

    Job remove;
    ASSERT_TRUE(remove.start(JobType::remove, {at("src"), at("dst")}, "/"));
    ASSERT_TRUE(wait_job(remove));
    EXPECT_FALSE(remove.snapshot().failed) << remove.snapshot().error;
    EXPECT_FALSE(exists(at("src")));
    EXPECT_FALSE(exists(at("dst")));
}

TEST_F(ExplorerFsTest, PathHelpers)
{
    EXPECT_EQ(normalize_path("/a//b/./c/../d/"), "/a/b/d");
    EXPECT_EQ(parent_path("/a/b"), "/a");
    EXPECT_EQ(parent_path("/"), "/");
    EXPECT_EQ(base_name("/a/b.txt"), "b.txt");
    EXPECT_EQ(join_path("/", "x"), "/x");
    EXPECT_EQ(join_path("/a", "x"), "/a/x");
    EXPECT_TRUE(is_inside("/a/b", "/a"));
    EXPECT_TRUE(is_inside("/a", "/a"));
    EXPECT_FALSE(is_inside("/ab", "/a"));
    EXPECT_TRUE(is_inside("/anything", "/"));
    EXPECT_EQ(classify("truc.MP4", false), Kind::video);
    EXPECT_EQ(classify("dossier.mp4", true), Kind::folder);
}

} // namespace
