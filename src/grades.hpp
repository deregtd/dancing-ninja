#pragma once

#include "judge.hpp"
#include "learning.hpp"

#include <memory>
#include <string_view>
#include <unordered_set>

struct sqlite3;
struct sqlite3_stmt;

namespace dancing_ninja {

std::optional<std::uint64_t> recordingFingerprint(const std::filesystem::path& music);
std::uint64_t chartFingerprint(std::uint64_t recording, const Chart& chart);
inline constexpr int songOffsetLimit = 500;
using FavoriteRecordings = std::unordered_set<std::uint64_t>;

class SongRecords {
public:
    explicit SongRecords(const std::filesystem::path& file);
    std::optional<Result> find(std::string_view profile, std::uint64_t chart);
    void record(std::string_view profile, std::uint64_t chart, const Result& result);
    int songOffset(std::uint64_t recording);
    void saveSongOffset(std::uint64_t recording, int milliseconds);
    FavoriteRecordings favorites(std::string_view profile);
    void toggleFavorite(std::string_view profile, std::uint64_t recording);
    LearningProgress learningProgress(std::string_view profile);
    void recordLesson(std::string_view profile, std::string_view lesson, LessonResult result);
    LearningUnlocks learningUnlocks(std::string_view profile);
    void unlockLearningColumn(std::string_view profile, int column);

private:
    using Statement = std::unique_ptr<sqlite3_stmt, int(*)(sqlite3_stmt*)>;
    Statement prepare(const char* sql);
    void preserveLearningColumnAccess();
    std::unique_ptr<sqlite3, int(*)(sqlite3*)> db_;
    Statement find_, record_, findOffset_, saveOffset_, findFavorites_, toggleFavorite_;
    Statement findLessons_, recordLesson_, findLearningUnlocks_, unlockLearningColumn_;
};

}  // namespace dancing_ninja
