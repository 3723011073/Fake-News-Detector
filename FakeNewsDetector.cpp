#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <limits>
#include <cmath>

// Fix for min/max macro conflict (common in Visual Studio projects)
#include <windows.h> 
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

#include <mysql.h> 

using std::cout;
using std::cerr;
using std::endl;
using std::string;
using std::vector;

// --- Global Connection and User State ---
MYSQL* conn;
int current_user_id = -1;

// --- Data Structures ---
struct News {
    string title;
    string source;
    string content;
};

// --- Core Utility and Logic ---

string escapeString(const string& str) {
    if (conn == NULL) return "";
    char* escaped = new char[str.length() * 2 + 1];
    mysql_real_escape_string(conn, escaped, str.c_str(), str.length());
    string result(escaped);
    delete[] escaped;
    return result;
}

static vector<News> getTrendingNews() {
    return {
        {"Election Results Stir Debate", "Global News",
         "The recent elections sparked mixed reactions among citizens and experts, focusing on voter turnout and mandate interpretation."},
        {"New Health Discovery: Major Breakthrough", "Health Daily",
         "Scientists have discovered a new potential treatment for diabetes after a long study involving human trials and rigorous research."},
        {"Celebrity Controversy Goes Viral", "SocialBuzz",
         "A viral post has taken the internet by storm and divided opinions among fans. The source seems highly sensational and lacks primary evidence."}
    };
}

static float analyzeTrust(const string& content) {
    string lower = content;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    float score = 0.65f;

    // Low score triggers 
    if (lower.find("viral") != string::npos ||
        lower.find("controversy") != string::npos ||
        lower.find("sensational") != string::npos)
        score -= 0.25f;

    // High score triggers 
    if (lower.find("scientist") != string::npos ||
        lower.find("study") != string::npos ||
        lower.find("research") != string::npos ||
        lower.find("rigorous") != string::npos)
        score += 0.25f;

    // Clamping logic
    return std::min(1.0f, std::max(0.0f, score));
}

static string labelFromScore(float s) {
    if (s >= 0.80f) return "REAL";
    if (s >= 0.50f) return "UNCERTAIN";
    return "FAKE";
}

// --- Database Setup and Storage Functions ---

void setupDatabase() {
    const char* sql_create_db = "CREATE DATABASE IF NOT EXISTS fake_news_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci";
    if (mysql_query(conn, sql_create_db)) {
        cerr << "MySQL C Error: Failed to create database: " << mysql_error(conn) << endl;
        return;
    }

    if (mysql_select_db(conn, "fake_news_db")) {
        cerr << "MySQL C Error: Failed to select database: " << mysql_error(conn) << endl;
        return;
    }
    cout << "Database 'fake_news_db' checked/created.\n";

    const char* sql_create_users =
        "CREATE TABLE IF NOT EXISTS users ("
        "user_id INT AUTO_INCREMENT PRIMARY KEY,"
        "username VARCHAR(255) NOT NULL UNIQUE,"
        "password_hash VARCHAR(255) NOT NULL,"
        "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP)";

    if (mysql_query(conn, sql_create_users)) {
        cerr << "MySQL C Error: Failed to create users table: " << mysql_error(conn) << endl;
    }

    const char* sql_create_posts =
        "CREATE TABLE IF NOT EXISTS posts ("
        "post_id INT AUTO_INCREMENT PRIMARY KEY,"
        "post_title VARCHAR(512),"
        "post_content TEXT,"
        "source_name VARCHAR(255),"
        "trust_score DOUBLE,"
        "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP)";

    if (mysql_query(conn, sql_create_posts)) {
        cerr << "MySQL C Error: Failed to create posts table: " << mysql_error(conn) << endl;
        return;
    }

    const char* sql_create_analysis =
        "CREATE TABLE IF NOT EXISTS analysis_results ("
        "analysis_id INT AUTO_INCREMENT PRIMARY KEY,"
        "post_id INT,"
        "credibility_score DOUBLE,"
        "analysis_summary TEXT,"
        "checked_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,"
        "FOREIGN KEY (post_id) REFERENCES posts(post_id) ON DELETE CASCADE)";

    if (mysql_query(conn, sql_create_analysis)) {
        cerr << "MySQL C Error: Failed to create analysis table: " << mysql_error(conn) << endl;
    }
    else {
        cout << "Required tables checked/created.\n";
    }
}

void storeArticleAndAnalysis(const News& n, float trust_score, const string& label) {
    string escaped_title = escapeString(n.title);
    string escaped_content = escapeString(n.content);
    string escaped_source = escapeString(n.source);

    string summary = "Label: " + label + "; Source: " + n.source;
    string escaped_summary = escapeString(summary);

    string sql_insert_post =
        "INSERT INTO posts (post_title, post_content, source_name, trust_score, created_at) VALUES ('"
        + escaped_title + "', '"
        + escaped_content + "', '"
        + escaped_source + "', "
        + std::to_string(trust_score) +
        ", NOW())";

    if (mysql_query(conn, sql_insert_post.c_str())) {
        cerr << "MySQL C Error: Post insert failed: " << mysql_error(conn) << endl;
        return;
    }

    unsigned long long post_id = mysql_insert_id(conn);

    string sql_insert_analysis = "INSERT INTO analysis_results (post_id, credibility_score, analysis_summary) VALUES ("
        + std::to_string(post_id) + ", "
        + std::to_string(trust_score) + ", '"
        + escaped_summary + "')";

    if (mysql_query(conn, sql_insert_analysis.c_str())) {
        cerr << "MySQL C Error: Analysis insert failed: " << mysql_error(conn) << endl;
    }
    else {
        cout << "   -> Article ID " << post_id << " stored.\n";
    }
}

void showAllPostsAndAnalyses() {
    cout << "\n--- All Batch-Processed News ---\n";

    const char* sql_select =
        "SELECT p.post_id, p.post_title, p.post_content, p.source_name, p.trust_score, a.analysis_summary, a.checked_at "
        "FROM posts p LEFT JOIN analysis_results a ON p.post_id = a.post_id ORDER BY p.created_at DESC";

    if (mysql_query(conn, sql_select)) {
        cerr << "MySQL C Error: SELECT failed: " << mysql_error(conn) << endl;
        return;
    }

    MYSQL_RES* res = mysql_store_result(conn);
    if (res == NULL) {
        cerr << "MySQL C Error: Failed to retrieve result: " << mysql_error(conn) << endl;
        return;
    }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(res))) {
        string analysis_summary = row[5] ? row[5] : "N/A";
        string label = "N/A";
        size_t label_start = analysis_summary.find("Label: ");
        size_t label_end = analysis_summary.find(";");
        if (label_start != string::npos && label_end != string::npos && label_end > label_start) {
            label = analysis_summary.substr(label_start + 7, label_end - (label_start + 7));
        }

        cout << "-------------------------------------------\n";
        cout << "TITLE: " << (row[1] ? row[1] : "N/A") << "\n";
        cout << "Score: " << (row[4] ? row[4] : "N/A")
            << " | Label: " << label
            << " | Source: " << (row[3] ? row[3] : "N/A")
            << "\nContent: " << (row[2] ? row[2] : "N/A") << "\n";
    }

    mysql_free_result(res);
}

// --- User Management Functions ---

void userSignUp() {
    string username, password;
    cout << "\n--- User Sign Up ---\n";
    cout << "Enter new username: ";
    std::cin >> username;
    cout << "Enter password: ";
    std::cin >> password;

    string escaped_user = escapeString(username);
    string escaped_pass = escapeString(password);

    string sql_insert_user = "INSERT INTO users (username, password_hash) VALUES ('"
        + escaped_user + "', '" + escaped_pass + "')";

    if (mysql_query(conn, sql_insert_user.c_str())) {
        if (mysql_errno(conn) == 1062) {
            cerr << "Error: Username already exists. Please choose another.\n";
        }
        else {
            cerr << "SignUp Failed: " << mysql_error(conn) << endl;
        }
    }
    else {
        cout << "SUCCESS: User '" << username << "' created. Please log in.\n";
    }
}

void userLogin() {
    string username, password;
    cout << "\n--- User Log In ---\n";
    cout << "Username: ";
    std::cin >> username;
    cout << "Password: ";
    std::cin >> password;

    string escaped_user = escapeString(username);
    string escaped_pass = escapeString(password);

    string sql_select_user = "SELECT user_id, password_hash FROM users WHERE username = '" + escaped_user + "'";

    if (mysql_query(conn, sql_select_user.c_str())) {
        cerr << "Login Error: " << mysql_error(conn) << endl;
        return;
    }

    MYSQL_RES* res = mysql_store_result(conn);
    if (!res || mysql_num_rows(res) == 0) {
        cout << "Login Failed: User not found.\n";
        mysql_free_result(res);
        return;
    }

    MYSQL_ROW row = mysql_fetch_row(res);
    string stored_hash = row[1] ? row[1] : "";

    if (stored_hash == escaped_pass) {
        current_user_id = std::stoi(row[0]);
        cout << "SUCCESS: Logged in as " << username << " (ID: " << current_user_id << ").\n";
    }
    else {
        cout << "Login Failed: Invalid password.\n";
    }

    mysql_free_result(res);
}

// --- Interactive Detector Feature ---

void interactivePrediction() {
    if (current_user_id == -1) {
        cout << "\n!! Access Denied: Please log in first (Option 2).\n";
        return;
    }

    cout << "\n--- Interactive Fake News Detector ---\n";
    cout << "You are logged in (User ID: " << current_user_id << ").\n";

    // CRITICAL FIX: Clear the input buffer before accepting string input
    // This removes the newline character left by std::cin >> choice
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

    string heading, content_snippet;

    cout << "Enter the News HEADING/TITLE: ";
    std::getline(std::cin, heading);

    cout << "Enter a short CONTENT snippet (e.g., 2-3 sentences): ";
    std::getline(std::cin, content_snippet);

    string full_text_for_analysis = heading + " " + content_snippet;

    float trust_score = analyzeTrust(full_text_for_analysis);
    string prediction_label = labelFromScore(trust_score);

    cout << "\n--- PREDICTION RESULT ---\n";
    cout << "Input Heading: " << heading << endl;
    cout << "Predicted Score: " << trust_score * 100.0f << "%\n";
    cout << "Prediction: **" << prediction_label << "**\n";
    cout << "-------------------------\n";
}


// --- Main Execution ---

int main() {
    cout << std::fixed << std::setprecision(2);

    // 1. Initialize MySQL object
    conn = mysql_init(NULL);
    if (conn == NULL) {
        cerr << "MySQL C Error: mysql_init failed.\n";
        return 1;
    }

    // 2. Connect to the MySQL server 
    if (mysql_real_connect(conn, "localhost", "appuser", "Vaibhavi@09",
        NULL, 3306, NULL, 0) == NULL) {
        cerr << "MySQL C Error: Connection failed. Check server status/credentials:\n" << mysql_error(conn) << "\n";
        mysql_close(conn);
        return 1;
    }

    cout << "Successfully connected to MySQL server (C API) on port 3306.\n";

    // 3. Set up database and tables 
    setupDatabase();

    // 4. Main Menu Loop
    int choice = 0;
    while (choice != 5) {
        cout << "\n======== MAIN MENU ========\n";
        cout << "Current User ID: " << (current_user_id != -1 ? std::to_string(current_user_id) : "NOT LOGGED IN") << endl;
        cout << "1. Sign Up (Create New User)\n";
        cout << "2. Log In\n";
        cout << "3. Use Interactive Detector\n";
        cout << "4. Show All Stored News (Batch Data)\n";
        cout << "5. Exit Program\n";
        cout << "Enter choice: ";

        if (!(std::cin >> choice)) {
            cerr << "Invalid input. Clearing buffer...\n";
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
            choice = 0;
        }

        switch (choice) {
        case 1:
            userSignUp();
            break;
        case 2:
            userLogin();
            break;
        case 3:
            interactivePrediction();
            break;
        case 4:
            showAllPostsAndAnalyses();
            break;
        case 5:
            cout << "Closing database connection and exiting.\n";
            break;
        default:
            cout << "Invalid choice. Try again.\n";
        }
    }

    mysql_close(conn);
    return 0;
}