// test_banking.cpp — executable specification for the banking domain.
//
// No test framework: a CHECK macro and a few counters. The point is that the
// money rules (deposits, minimum balances, overdraft, fees) are pinned down by
// assertions instead of by reading the code and hoping.
//
// Build and run via tests/run_tests.sh — it builds into a temp directory and
// runs from there, so a save() during testing never touches real data files.

#include "Admin.h"
#include "Bank.h"
#include "BankSystem.h"
#include "CheckingAccount.h"
#include "Customer.h"
#include "Exceptions.h"
#include "FileStorage.h"
#include "SavingsAccount.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace std;

static int g_pass = 0;
static int g_fail = 0;
static string g_section = "";

static void section(const string& name) {
    g_section = name;
    cout << "\n[" << name << "]\n";
}

static void check(bool ok, const string& what, int line) {
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        cout << "  FAIL  line " << line << ": " << what << "\n";
    }
}

static void checkNear(double got, double want, const string& what, int line) {
    const bool ok = fabs(got - want) < 1e-9;
    if (!ok) {
        cout << "  FAIL  line " << line << ": " << what
             << "  (got " << got << ", want " << want << ")\n";
    }
    ok ? ++g_pass : ++g_fail;
}

#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_NEAR(got, want) checkNear((got), (want), #got " == " #want, __LINE__)
#define CHECK_THROWS(expr, ExType)                       \
    do {                                                 \
        bool caught = false;                             \
        try {                                            \
            expr;                                        \
        } catch (const ExType&) {                        \
            caught = true;                               \
        } catch (...) {                                  \
        }                                                \
        check(caught, #expr " throws " #ExType, __LINE__); \
    } while (0)

// ---------------------------------------------------------------------------

static void test_deposit() {
    section("deposit");
    SavingsAccount acc("S001", 1000.0, 0.05, 100.0, "B001");

    acc.deposit(250.0);
    CHECK_NEAR(acc.getBalance(), 1250.0);

    CHECK_THROWS(acc.deposit(0.0), InvalidAmountException);
    CHECK_THROWS(acc.deposit(-1.0), InvalidAmountException);
    CHECK_THROWS(acc.deposit(NAN), InvalidAmountException);
    CHECK_THROWS(acc.deposit(INFINITY), InvalidAmountException);

    // A rejected deposit must not have moved the balance.
    CHECK_NEAR(acc.getBalance(), 1250.0);
}

static void test_savings_rules() {
    section("savings: minimum balance");
    SavingsAccount acc("S002", 1000.0, 0.05, 100.0, "B001");

    acc.withdraw(400.0);
    CHECK_NEAR(acc.getBalance(), 600.0);

    // Would drop below the 100 minimum -> refused, balance unchanged.
    CHECK_THROWS(acc.withdraw(501.0), InsufficientFundsException);
    CHECK_NEAR(acc.getBalance(), 600.0);

    // Landing exactly on the minimum is allowed - the boundary, not the middle.
    acc.withdraw(500.0);
    CHECK_NEAR(acc.getBalance(), 100.0);

    CHECK_THROWS(acc.withdraw(0.0), InvalidAmountException);
    CHECK_THROWS(acc.withdraw(-50.0), InvalidAmountException);
}

static void test_interest() {
    section("savings: interest");
    SavingsAccount acc("S003", 1000.0, 0.05, 100.0, "B001");

    acc.applyInterest();
    CHECK_NEAR(acc.getBalance(), 1050.0);

    acc.applyInterest();
    CHECK_NEAR(acc.getBalance(), 1102.5);
}

static void test_checking_overdraft() {
    section("checking: overdraft and fee");
    CheckingAccount acc("C001", 100.0, 50.0, 2.0, "B001");

    // 100 - (30 + 2 fee) = 68
    acc.withdraw(30.0);
    CHECK_NEAR(acc.getBalance(), 68.0);

    // Allowed to go negative, down to -overdraftLimit.
    acc.withdraw(100.0);            // 68 - 102 = -34
    CHECK_NEAR(acc.getBalance(), -34.0);

    // One more would breach -50: -34 - (17 + 2) = -53
    CHECK_THROWS(acc.withdraw(17.0), InsufficientFundsException);
    CHECK_NEAR(acc.getBalance(), -34.0);

    // Exactly to the limit: -34 - (14 + 2) = -50
    acc.withdraw(14.0);
    CHECK_NEAR(acc.getBalance(), -50.0);

    CHECK_THROWS(acc.withdraw(0.0), InvalidAmountException);
}

static void test_customer() {
    section("customer");
    Customer c("1001", "Ali Valiyev", "01011112222", "ali@example.com", "s3cret");

    CHECK(c.verifyPassword("s3cret"));
    CHECK(!c.verifyPassword("wrong"));
    CHECK(!c.verifyPassword(""));

    SavingsAccount* s = new SavingsAccount("S100", 500.0, 0.05, 100.0, "B001");
    CheckingAccount* k = new CheckingAccount("C100", 300.0, 50.0, 2.0, "B001");
    c.addAccount(s);
    c.addAccount(k);

    CHECK(c.getAccounts().size() == 2);
    CHECK_NEAR(c.getTotalBalance(), 800.0);
    CHECK(c.findAccount("S100") == s);
    CHECK(c.findAccount("NOPE") == nullptr);
}

static void test_bank_opens_accounts() {
    section("bank: opening accounts");
    BankSystem sys;
    Bank* bank = sys.findBank("B001");
    CHECK(bank != nullptr);

    Customer* c = sys.registerCustomer("Nodira", "01099998888",
                                       "nodira@example.com", "pw123");
    CHECK(c != nullptr);

    string savingsNo = bank->openSavingsAccount(c, 1500.0, 200.0);
    CHECK(!savingsNo.empty());
    CHECK(c->findAccount(savingsNo) != nullptr);
    CHECK_NEAR(c->findAccount(savingsNo)->getBalance(), 1500.0);

    string checkingNo = bank->openCheckingAccount(c, 100.0, 100.0);
    CHECK(!checkingNo.empty());
    CHECK(savingsNo != checkingNo);
    CHECK(c->getAccounts().size() == 2);

    // loginCustomer reports failure by THROWING, unlike findBank/findAccount
    // which return nullptr. Pin both behaviours so that inconsistency is
    // recorded rather than rediscovered by crash.
    CHECK_THROWS(sys.loginCustomer("nodira@example.com", "bad"), BankingException);
    CHECK_THROWS(sys.loginCustomer("nobody@example.com", "pw123"), BankingException);
    CHECK(sys.loginCustomer("nodira@example.com", "pw123") == c);
    CHECK(sys.loginCustomer("01099998888", "pw123") == c);   // phone works too

    // Admin seed account from the default constructor.
    CHECK(sys.getAdmin().login("admin", "admin"));
    CHECK(!sys.getAdmin().login("admin", "nope"));
}

static void test_persistence_round_trip() {
    section("persistence: save then load");
    string customerId;

    {
        BankSystem sys;
        Bank* bank = sys.findBank("B001");
        Customer* c = sys.registerCustomer("Rustam", "01077776666",
                                           "rustam@example.com", "pw999");
        customerId = c->getCustomerId();
        string no = bank->openSavingsAccount(c, 2000.0, 100.0);
        c->findAccount(no)->deposit(500.0);          // 2500
        sys.save();
    }

    BankSystem reloaded;
    FileStorage::load(reloaded);

    Customer* back = reloaded.findCustomer(customerId);
    CHECK(back != nullptr);
    if (back != nullptr) {
        CHECK(back->getFullName() == "Rustam");
        CHECK(back->verifyPassword("pw999"));
        CHECK(back->getAccounts().size() == 1);
        CHECK_NEAR(back->getTotalBalance(), 2500.0);
    }
}

// Runs one test function, turning an escaped exception into a reported failure.
// Without this, a rule change that throws where the test did not expect it
// aborts the process and the summary never prints.
static void runTest(const string& name, void (*fn)()) {
    try {
        fn();
    } catch (const exception& e) {
        section(name);
        ++g_fail;
        cout << "  FAIL  unexpected exception: " << e.what() << "\n";
    } catch (...) {
        section(name);
        ++g_fail;
        cout << "  FAIL  unexpected non-standard exception\n";
    }
}

int main() {
    cout << "banking domain tests\n";

    runTest("deposit", test_deposit);
    runTest("savings: minimum balance", test_savings_rules);
    runTest("savings: interest", test_interest);
    runTest("checking: overdraft and fee", test_checking_overdraft);
    runTest("customer", test_customer);
    runTest("bank: opening accounts", test_bank_opens_accounts);
    runTest("persistence: save then load", test_persistence_round_trip);

    cout << "\n" << (g_pass + g_fail) << " checks: "
         << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
