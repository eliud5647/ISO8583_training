#include "database.hpp"

#include <utility>

namespace payment_gateway {

Database::Database(const std::string& filename) {
    // TODO: sqlite3_open_v2(), busy_timeout, connection failure cleanup.
    // A connection must belong to one worker. Initialize WAL once for file DB.
    db_ = nullptr;
    int rc = sqlite3_open_v2(filename.c_str(), &db_,
                         SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
         /* read sqlite3_errmsg(db), close, throw */
        std::string error = db_ ? sqlite3_errmsg(db_) : "open failed";
        if (db_) sqlite3_close(db_);
        throw DatabaseError(error);

    }
    sqlite3_busy_timeout(db_, 5000);   // wait up to 5 seconds if the database is locked

    execute_trusted("PRAGMA journal_mode = WAL;");
    execute_trusted("PRAGMA foreign_keys = ON;");
    
    
}
Database::~Database() noexcept {
    // TODO: close the owned connection; ensure all statements finalized first.
    sqlite3_close(db_);
}
Statement Database::prepare(const std::string& sql) {
    // TODO: sqlite3_prepare_v2; reject trailing SQL beyond one statement.
    sqlite3_stmt* stm=nullptr;
    const char* tail = nullptr;
    int64_t rc = sqlite3_prepare_v2(db_,sql.c_str(),-1,&stm,&tail);
    if (rc != SQLITE_OK) throw DatabaseError(sqlite3_errmsg(db_));
    return Statement(stm);
}
void Database::execute_trusted(const std::string& sql) {
    // TODO: sqlite3_exec; for fixed, application-controlled SQL only.
    char* error=nullptr;
    int rc = sqlite3_exec(db_,sql.c_str(),nullptr,nullptr,&error);
    if(rc != SQLITE_OK){
        std::string msg = error ? error : sqlite3_errmsg(db_);
        sqlite3_free(error);
        throw DatabaseError(msg);
    }

   
}
Transaction Database::begin_transaction() {
    // TODO: BEGIN IMMEDIATE; construct a rollback-on-destruction guard.
    execute_trusted("BEGIN IMMEDIATE");
    return Transaction(*this);
}
std::int64_t Database::last_insert_id() const {
    // TODO: sqlite3_last_insert_rowid.
    int64_t id = sqlite3_last_insert_rowid(db_);
    return id ;

}
int Database::changes() const {
    // TODO: sqlite3_changes.
    int affected = sqlite3_changes(db_);
    return affected;

}

Statement::Statement(sqlite3_stmt* statement) noexcept : statement_(statement) {}
Statement::~Statement() noexcept {
    // TODO: sqlite3_finalize(statement_). Must not throw.
    sqlite3_finalize(statement_);
}
Statement::Statement(Statement&& other) noexcept : statement_(other.statement_) {
    other.statement_ = nullptr;
}
Statement& Statement::operator=(Statement&& other) noexcept {
    // TODO: finalize currently owned statement before taking other's pointer.
    sqlite3_finalize(statement_);
    if (this != &other) { statement_ = other.statement_; other.statement_ = nullptr; }
    return *this;
}
void Statement::bind(int index, std::int64_t value) {
    // TODO: sqlite3_bind_int64; validate index and return code.
    if(index < 1 || index > sqlite3_bind_parameter_count(statement_)){
        throw DatabaseError("Index out on range");
    }
    int rc = sqlite3_bind_int64(statement_,index,value);

    if(rc != SQLITE_OK){
        
        throw DatabaseError(sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
    
}
void Statement::bind(int index, std::string_view value) {
    // TODO: sqlite3_bind_text(..., SQLITE_TRANSIENT), length check.
    if(index < 1 || index > sqlite3_bind_parameter_count(statement_)){
        throw DatabaseError("Index out on range");
    }
    int rc = sqlite3_bind_text(statement_,index,value.data(),-1,SQLITE_TRANSIENT);
    if(rc != SQLITE_OK){
        throw DatabaseError(sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
}
void Statement::bind_null(int index) {
    if(index < 1 || index > sqlite3_bind_parameter_count(statement_)){
        throw DatabaseError("Index out on range");
    }
    int rc = sqlite3_bind_null(statement_,index);
    if(rc != SQLITE_OK){
        throw DatabaseError(sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
}
void Statement::bind(std::string_view name, std::int64_t value) {
    std::string name_t(name);
    int index =sqlite3_bind_parameter_index(statement_,name_t.c_str());
    bind(index,value);
}
void Statement::bind(std::string_view name, std::string_view value) {
    std::string name_t(name);
    int index =sqlite3_bind_parameter_index(statement_,name_t.c_str());
    bind(index,value);
}

bool Statement::step() {
    // TODO: sqlite3_step: SQLITE_ROW/SQLITE_DONE/errors.
    int rc = sqlite3_step(statement_);
    if (rc==SQLITE_DONE){
        return false;
    }
    if(rc == SQLITE_ROW){
        return true;
    }
    throw DatabaseError("step error");
}
std::int64_t Statement::column_int64(int column) const {
    int64_t id = sqlite3_column_int64(statement_, column);
    return id;
}
std::string Statement::column_text(int column) const {
    const unsigned char* text = sqlite3_column_text(statement_, column);
    return text ? reinterpret_cast<const char*>(text) : "";
}
bool Statement::column_is_null(int column) const {
    (void)column;
    throw DatabaseError("TODO: column null check");
}
void Statement::reset() {
    // TODO: sqlite3_reset + sqlite3_clear_bindings; check errors.
    int rc_r = sqlite3_reset(statement_);
    if(rc_r != SQLITE_OK){
        throw DatabaseError(sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
    int rc_c = sqlite3_clear_bindings(statement_);
    
    if(rc_c != SQLITE_OK){
        throw DatabaseError(sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
}    

Transaction::Transaction(Database& database) : database_(&database), active_(true) {}
Transaction::~Transaction() noexcept {
    // TODO: ROLLBACK if active_ (must not throw; log safely if necessary).
    if(active_){
        database_->execute_trusted("ROLLBACK");
    }

}
Transaction::Transaction(Transaction&& other) noexcept
    : database_(other.database_), active_(other.active_) {
    other.database_ = nullptr; other.active_ = false;
}
Transaction& Transaction::operator=(Transaction&& other) noexcept {
    // TODO: rollback own active transaction before taking ownership.
    if (this != &other) {
        database_ = other.database_; active_ = other.active_;
        other.database_ = nullptr; other.active_ = false;
    }
    return *this;
}
void Transaction::commit() {
    // TODO: COMMIT; mark inactive only after successful commit.
    if (!active_ || !database_) return;
    database_->execute_trusted("COMMIT");
    active_=false;
}
void Transaction::rollback() {
    // TODO: ROLLBACK; mark inactive after successful rollback.
    if (!active_ || !database_) return;
    database_->execute_trusted("ROLLBACK");
    active_=false;
}

} // namespace payment_gateway
