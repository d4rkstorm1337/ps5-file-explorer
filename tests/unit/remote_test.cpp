// PS5 File Explorer - host tests for the FTP/SMB connection registry and URIs.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "fs/explorer_fs.hpp"
#include "net/remote.hpp"
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include <string>
#include <unistd.h>

namespace
{
using hui::remote::Config;
using hui::remote::Protocol;

class RemoteRegistryTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (const char *old = std::getenv("PS5_EXPLORER_NETWORK_INI"))
            had_env_ = true, old_env_ = old;
        char pattern[] = "/tmp/ps5-explorer-net-XXXXXX";
        const char *dir = mkdtemp(pattern);
        ASSERT_NE(dir, nullptr);
        directory_ = dir;
        ini_ = directory_ + "/network.ini";
        setenv("PS5_EXPLORER_NETWORK_INI", ini_.c_str(), 1);
        hui::remote::reload();
    }

    void TearDown() override
    {
        if (had_env_)
            setenv("PS5_EXPLORER_NETWORK_INI", old_env_.c_str(), 1);
        else
            unsetenv("PS5_EXPLORER_NETWORK_INI");
        hui::remote::reload();
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    Config ftp_config()
    {
        Config config;
        config.protocol = Protocol::ftp;
        config.name = "PC salon";
        config.host = "192.168.1.20";
        config.user = "bob";
        config.password = "secret";
        config.path = "/partage";
        return config;
    }

    bool had_env_ = false;
    std::string old_env_;
    std::string directory_;
    std::string ini_;
};

TEST_F(RemoteRegistryTest, PersistsAndBuildsUris)
{
    Config config = ftp_config();
    std::string error;
    ASSERT_TRUE(hui::remote::add_config(config, error)) << error;
    EXPECT_EQ(config.id, "ftp1");
    EXPECT_EQ(config.port, 21);
    EXPECT_EQ(hui::remote::root_uri(config), "ftp://ftp1");

    hui::remote::reload();
    const Config *saved = hui::remote::find("ftp1");
    ASSERT_NE(saved, nullptr);
    EXPECT_EQ(saved->name, "PC salon");
    EXPECT_EQ(saved->host, "192.168.1.20");
    EXPECT_EQ(saved->user, "bob");
    EXPECT_EQ(saved->password, "secret");
    EXPECT_EQ(saved->path, "/partage");

    Config parsed;
    std::string rel;
    ASSERT_TRUE(hui::remote::parse_uri("ftp://ftp1/dossier/fichier.txt", parsed, rel));
    EXPECT_EQ(parsed.id, "ftp1");
    EXPECT_EQ(rel, "/dossier/fichier.txt");
    ASSERT_TRUE(hui::remote::parse_uri("ftp://ftp1", parsed, rel));
    EXPECT_EQ(rel, "/");
    EXPECT_FALSE(hui::remote::parse_uri("smb://ftp1/x", parsed, rel));
    EXPECT_FALSE(hui::remote::parse_uri("ftp://inconnu/x", parsed, rel));
}

TEST_F(RemoteRegistryTest, ValidatesAddressesAndUpdatesExistingIds)
{
    std::string error;
    Config invalid = ftp_config();
    invalid.host = "pc-de-salon.local";
    EXPECT_FALSE(hui::remote::add_config(invalid, error));
    EXPECT_FALSE(error.empty());

    Config too_high = ftp_config();
    too_high.port = 70000;
    EXPECT_FALSE(hui::remote::add_config(too_high, error));

    Config config = ftp_config();
    ASSERT_TRUE(hui::remote::add_config(config, error)) << error;
    const std::string id = config.id;
    config.host = "192.168.1.21";
    config.port = 2121;
    config.name = "PC bureau";
    ASSERT_TRUE(hui::remote::add_config(config, error)) << error;
    EXPECT_EQ(config.id, id);
    hui::remote::reload();
    ASSERT_EQ(hui::remote::configs().size(), 1u);
    EXPECT_EQ(hui::remote::configs()[0].host, "192.168.1.21");
    EXPECT_EQ(hui::remote::configs()[0].port, 2121);
    EXPECT_EQ(hui::remote::configs()[0].name, "PC bureau");
}

TEST_F(RemoteRegistryTest, SmbValidationAndUnavailableOnHost)
{
    Config smb;
    smb.protocol = Protocol::smb;
    smb.host = "192.168.1.30";
    smb.share = "/Partage/";
    smb.domain = "MAISON";
    std::string error;
    ASSERT_TRUE(hui::remote::add_config(smb, error)) << error;
    EXPECT_EQ(smb.id, "smb1");
    EXPECT_EQ(smb.share, "Partage");
    EXPECT_EQ(smb.port, 445);
    EXPECT_EQ(hui::remote::root_uri(smb), "smb://smb1");
    Config without_share;
    without_share.protocol = Protocol::smb;
    without_share.host = "192.168.1.31";
    EXPECT_FALSE(hui::remote::add_config(without_share, error));

    hui::remote::RemoteStat info;
    EXPECT_FALSE(hui::remote::stat(smb, "/", info, error));
    EXPECT_NE(error.find("PS5"), std::string::npos);
}

TEST_F(RemoteRegistryTest, RemotePathsAndPlaces)
{
    Config config = ftp_config();
    std::string error;
    ASSERT_TRUE(hui::remote::add_config(config, error)) << error;
    const std::string root = hui::remote::root_uri(config);
    EXPECT_EQ(hui::fsx::normalize_path(root + "/a//b/../c"), root + "/a/c");
    EXPECT_EQ(hui::fsx::normalize_path(root + "/"), root);
    EXPECT_EQ(hui::fsx::parent_path(root), root);
    EXPECT_EQ(hui::fsx::parent_path(root + "/a"), root);
    EXPECT_EQ(hui::fsx::parent_path(root + "/a/b"), root + "/a");
    EXPECT_EQ(hui::fsx::base_name(root + "/a/b.txt"), "b.txt");
    EXPECT_EQ(hui::fsx::join_path(root, "x"), root + "/x");
    EXPECT_EQ(hui::fsx::join_path(root + "/a", "x"), root + "/a/x");
    EXPECT_TRUE(hui::fsx::is_inside(root + "/a", root));
    EXPECT_FALSE(hui::fsx::is_inside("/home", root));
    EXPECT_FALSE(hui::fsx::is_inside(root, "/"));
    EXPECT_TRUE(hui::fsx::is_inside("/home", "/"));

    const std::vector<hui::fsx::Place> places = hui::fsx::discover_places();
    bool found = false;
    for (const hui::fsx::Place &place : places)
    {
        if (place.path == root)
        {
            found = true;
            EXPECT_EQ(place.name, "PC salon");
        }
    }
    EXPECT_TRUE(found);

    EXPECT_TRUE(hui::remote::remove_config(config.id, error)) << error;
    hui::remote::reload();
    EXPECT_TRUE(hui::remote::configs().empty());
    EXPECT_FALSE(hui::remote::remove_config(config.id, error));
}
} // namespace
