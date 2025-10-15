#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <mysqlx/xdevapi.h>

using std::cout;
using std::cerr;
using std::endl;

struct News {
    std::string title;
    std::string source;
    std::string content;
};

static std::vector<News> getTrendingNews() {
    return {
        {"Election Results Stir Debate", "Global News",
         "The recent elections sparked mixed reactions among citizens and experts."},
        {"New Health Discovery", "Health Daily",
         "Scientists have discovered a new potential treatment for diabetes after a long study."},
        {"Celebrity Controversy Goes Viral", "SocialBuzz",
         "A viral post has taken the internet by storm and divided opinions among fans."}
    };
}

static float analyzeTrust(const std::string& content) {
    std::string lower = content;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    if (lower.find("viral") != std::string::npos || lower.find("controversy") != std::string::npos)
        return 0.40f;
    if (lower.find("scientist") != std::string::npos || lower.find("study") != std::string::npos ||
        lower.find("research") != std::string::npos)
        return 0.90f;
    return 0.70f;
}

static std::string labelFromScore(float s) {
    if (s >= 0.80f) return "REAL";
    if (s >= 0.50f) return "UNCERTAIN";
    return "FAKE";
}

void storeArticleAndAnalysis(mysqlx::Session& sess, const News& n, float trust_score, const std::string& label) {
    mysqlx::Schema db = sess.getSchema("fake_news_db");
    mysqlx::Table posts = db.getTable("posts");
    mysqlx::Table analysis = db.getTable("analysis_results");

    mysqlx::RowResult r = posts.insert("post_content", "source_name", "trust_score", "created_at")
        .values(n.title + " - " + n.content, n.source, trust_score, mysqlx::expr("NOW()"))
        .execute();

    mysqlx::Row ids = r.getGeneratedIds().fetchOne();
    int post_id = 0;
    if (!ids.isNull() && ids[0].isNumber()) {
        post_id = ids[0].get<int>();
    }
    else {
        mysqlx::SqlResult q = sess.sql("SELECT LAST_INSERT_ID()").execute();
        mysqlx::Row one = q.fetchOne();
        if (!one.isNull()) post_id = one[0].get<int>();
    }

    std::string summary = "Label: " + label + "; Source: " + n.source;
    analysis.insert("post_id", "credibility_score", "analysis_summary")
        .values(post_id, trust_score, summary)
        .execute();
}

void showAllPostsAndAnalyses(mysqlx::Session& sess) {
    cout << "\n--- All Posts & Analyses ---\n";
    mysqlx::SqlResult res = sess.sql(
        "SELECT p.post_id, p.post_content, p.source_name, p.trust_score, a.analysis_summary, a.checked_at "
        "FROM posts p LEFT JOIN analysis_results a ON p.post_id = a.post_id ORDER BY p.created_at DESC")
        .execute();

    for (mysqlx::Row row : res) {
        int post_id = row[0].get<int>();
        std::string content = row[1].isNull() ? std::string("N/A") : row[1].get<std::string>();
        std::string source = row[2].isNull() ? std::string("N/A") : row[2].get<std::string>();
        double trust = row[3].isNull() ? 0.0 : row[3].get<double>();
        std::string analysis = row[4].isNull() ? std::string("N/A") : row[4].get<std::string>();
        std::string checked_at = row[5].isNull() ? std::string("N/A") : row[5].get<std::string>();
        cout << "#" << post_id << " | " << source << "\n"
            << "   Content: " << content << "\n"
            << "   TrustScore: " << trust << " (" << labelFromScore(static_cast<float>(trust)) << ")\n"
            << "   Analysis: " << analysis << " | Time: " << checked_at << "\n\n";
    }
}

int main() {
    try {
        mysqlx::Session sess("localhost", 33060, "appuser", "AppPass123!");
        cout << "Connected to fake_news_db using X DevAPI\n";
    }
    catch (const mysqlx::Error& e) {
        cerr << "MySQL X Error: " << e.what() << "\n";
    }
    catch (const std::exception& e) {
        cerr << "Error: " << e.what() << "\n";
    }
    return 0;
}
