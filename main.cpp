#define UNICODE
#define _UNICODE
#include <windows.h>
#include <libpq-fe.h>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <commctrl.h>
#include <vector>
#include <string>
#include <algorithm>
#include <initializer_list>

#ifdef _MSC_VER
#pragma comment(linker, "/subsystem:windows /entry:mainCRTStartup")
#pragma comment(lib, "comctl32.lib")
#endif

using namespace std;

struct MenuItem {
    int id;
    string name;
    int64_t price;
};

struct Table {
    int number;
    int capacity;
    bool isOccupied;
};

struct OrderItem {
    int id;
    MenuItem item;
    string status;
};

struct Order {
    int id;
    int tableNumber;
    bool sent;
    vector<OrderItem> items;
    string status;
    int currentCookingIndex = -1;

    int64_t getTotal() const {
        int64_t total = 0;
        for (const auto& entry : items) total += entry.item.price;
        return total;
    }

    bool canBeCompleted() const {
        return !items.empty() && all_of(items.begin(), items.end(),
            [](const OrderItem& entry) { return entry.status == "Подано"; });
    }

    int itemWithStatus(const string& wanted) const {
        const auto item = find_if(items.begin(), items.end(),
            [&](const OrderItem& entry) { return entry.status == wanted; });
        return item == items.end() ? 0 : item->id;
    }
};

class DataManager {
    unique_ptr<PGconn, decltype(&PQfinish)> connection{nullptr, PQfinish};
    using Result = unique_ptr<PGresult, decltype(&PQclear)>;
    vector<Table> tables;
    vector<MenuItem> menu;
    vector<Order> orders;
    vector<string> log;
    int64_t dailyRevenue = 0;
    int64_t closedToday = 0;

    Result query(const char* sql, initializer_list<string> parameters = {}) {
        vector<const char*> values;
        for (const auto& parameter : parameters) values.push_back(parameter.c_str());
        Result result(PQexecParams(connection.get(), sql, static_cast<int>(values.size()),
            nullptr, values.data(), nullptr, nullptr, 0), PQclear);
        if (!result || (PQresultStatus(result.get()) != PGRES_TUPLES_OK &&
                        PQresultStatus(result.get()) != PGRES_COMMAND_OK)) {
            throw runtime_error(result ? PQresultErrorMessage(result.get())
                                       : PQerrorMessage(connection.get()));
        }
        return result;
    }

    int executeOnce(const string& action, int orderOrTable, int target = 0) {
        if (!connection || PQstatus(connection.get()) != CONNECTION_OK) connect();
        // Allocate the identifier before any mutation; reuse it after transport failure.
        auto allocated = query("SELECT gen_random_uuid()");
        const string requestId = field(allocated, 0, 0);
        auto execute = [&]() {
            auto result = query("SELECT restaurant.execute_once($1::uuid,$2::text,$3::integer,$4::integer)",
                {requestId, action, to_string(orderOrTable), to_string(target)});
            return stoi(field(result, 0, 0));
        };
        try {
            return execute();
        } catch (const runtime_error&) {
            // Business errors must not be retried. A broken connection has an unknown
            // commit outcome, so retry exactly the same id after reconnecting.
            if (PQstatus(connection.get()) == CONNECTION_OK) throw;
            try {
                connect();
                return execute();
            } catch (const runtime_error&) {
                throw runtime_error("Не удалось подтвердить команду. Обновите состояние и проверьте "
                    "операцию перед повтором. Идентификатор: " + requestId);
            }
        }
    }

    static const char* field(const Result& result, int row, int column) {
        return PQgetvalue(result.get(), row, column);
    }

    static string itemStatus(const string& code) {
        if (code == "cooking") return "Готовится";
        if (code == "ready") return "Готово";
        if (code == "served") return "Подано";
        return "В ожидании";
    }

public:
    void connect() {
        connection.reset(PQconnectdb("connect_timeout=5 application_name=restaurant_pos"));
        if (!connection) throw runtime_error("Не удалось создать подключение PostgreSQL.");
        if (PQstatus(connection.get()) != CONNECTION_OK ||
            PQsetClientEncoding(connection.get(), "UTF8") != 0) {
            throw runtime_error(PQerrorMessage(connection.get()));
        }
        query("SET statement_timeout = '5s'");
        reload();
    }

    void refresh() {
        if (connection && PQstatus(connection.get()) == CONNECTION_OK) reload();
        else connect();
    }

    void reload() {
        vector<Table> loadedTables;
        vector<MenuItem> loadedMenu;
        vector<Order> loadedOrders;
        vector<string> loadedLog;
        query("BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY");
        try {
            auto result = query(
                "SELECT t.id, t.seats, exists(SELECT FROM restaurant.orders o WHERE "
                "o.table_id=t.id AND o.closed_at IS NULL) FROM restaurant.dining_tables t ORDER BY t.id");
            for (int row = 0; row < PQntuples(result.get()); ++row) {
                loadedTables.push_back({stoi(field(result, row, 0)), stoi(field(result, row, 1)),
                    *field(result, row, 2) == 't'});
            }
            result = query("SELECT id,name,price_kopecks FROM restaurant.menu WHERE active ORDER BY id");
            for (int row = 0; row < PQntuples(result.get()); ++row) {
                loadedMenu.push_back({stoi(field(result, row, 0)), field(result, row, 1),
                    stoll(field(result, row, 2))});
            }
            result = query(
                "SELECT o.id,o.table_id,o.sent_at IS NOT NULL,i.id,i.menu_id,i.name,"
                "i.price_kopecks,i.status FROM restaurant.orders o "
                "LEFT JOIN restaurant.order_items i ON i.order_id=o.id "
                "WHERE o.closed_at IS NULL ORDER BY o.id,i.id");
            for (int row = 0; row < PQntuples(result.get()); ++row) {
                const int id = stoi(field(result, row, 0));
                if (loadedOrders.empty() || loadedOrders.back().id != id) {
                    loadedOrders.push_back({id, stoi(field(result, row, 1)),
                        *field(result, row, 2) == 't', {}, ""});
                }
                if (!PQgetisnull(result.get(), row, 3)) {
                    auto& order = loadedOrders.back();
                    const auto status = itemStatus(field(result, row, 7));
                    if (status == "Готовится") order.currentCookingIndex = static_cast<int>(order.items.size());
                    order.items.push_back({stoi(field(result, row, 3)),
                        {stoi(field(result, row, 4)), field(result, row, 5), stoll(field(result, row, 6))},
                        status});
                }
            }
            for (auto& order : loadedOrders) {
                if (!order.sent) order.status = "Новый";
                else if (order.canBeCompleted()) order.status = "Подано";
                else if (order.currentCookingIndex >= 0) order.status = "Готовится";
                else order.status = "Готов";
            }
            result = query(
                "SELECT 'Заказ #' || order_id || ' | ' || message FROM "
                "(SELECT id,order_id,message FROM restaurant.kitchen_log ORDER BY id DESC LIMIT 20) e "
                "ORDER BY id");
            for (int row = 0; row < PQntuples(result.get()); ++row) loadedLog.emplace_back(field(result, row, 0));
            result = query(
                "SELECT coalesce((SELECT revenue_kopecks FROM restaurant.daily_revenue "
                "WHERE business_day=restaurant.current_day()),0), "
                "coalesce((SELECT orders_closed FROM restaurant.daily_revenue "
                "WHERE business_day=restaurant.current_day()),0)");
            const auto revenue = stoll(field(result, 0, 0));
            const auto closed = stoll(field(result, 0, 1));
            query("COMMIT");
            tables.swap(loadedTables);
            menu.swap(loadedMenu);
            orders.swap(loadedOrders);
            log.swap(loadedLog);
            dailyRevenue = revenue;
            closedToday = closed;
        } catch (...) {
            Result rollback(PQexec(connection.get(), "ROLLBACK"), PQclear);
            throw;
        }
    }

    const vector<Table>& getTables() const { return tables; }
    const vector<MenuItem>& getMenu() const { return menu; }
    const vector<Order>& getActiveOrders() const { return orders; }
    const vector<string>& getKitchenLog() const { return log; }
    int64_t getTotalRevenue() const { return dailyRevenue; }
    int64_t getClosedToday() const { return closedToday; }

    vector<Order> getKitchenOrders() const {
        vector<Order> result;
        for (const auto& order : orders) if (order.sent) result.push_back(order);
        return result;
    }

    const Order* getOrderById(int id) const {
        const auto found = find_if(orders.begin(), orders.end(),
            [id](const Order& order) { return order.id == id; });
        return found == orders.end() ? nullptr : &*found;
    }

    bool createOrder(int table) {
        return executeOnce("open", table) > 0;
    }

    bool act(int order, const string& action, int target = 0) {
        return executeOnce(action, order, target) == 1;
    }
};

wstring Wide(const string& value) {
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(),
        static_cast<int>(value.size()), nullptr, 0);
    wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
        result.data(), size);
    return result;
}

void SetText(HWND control, const string& value) {
    SetWindowTextW(control, Wide(value).c_str());
}

void AddLine(HWND list, const string& value) {
    const auto text = Wide(value);
    SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
}

string Money(int64_t kopecks) {
    const int remainder = static_cast<int>(kopecks % 100);
    return to_string(kopecks / 100) +
        (remainder ? "," + string(remainder < 10 ? "0" : "") + to_string(remainder) : "") + " руб.";
}

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ ====================
DataManager dataManager;
HWND hMainWindow;

HWND hTableList, hMenuList, hOrderList, hActiveOrdersList;
HWND hCreateOrderBtn, hAddItemBtn, hCompleteOrderBtn, hSendToKitchenBtn;
HWND hStatusText, hSwitchToKitchenBtn, hRevenueText;

HWND hKitchenOrdersList, hKitchenLogList, hKitchenStatsText, hKitchenStatsSecondary;
HWND hStartCookingBtn, hCompleteItemBtn, hMarkServedBtn;
HWND hSwitchToHallBtn, hRefreshBtn;
HWND hHallTitle, hKitchenTitle;
HWND hTableLabel, hMenuLabel, hActiveOrdersLabel, hOrderLabel;
HWND hKitchenOrdersLabel, hKitchenLogLabel, hKitchenStatsLabel;
HFONT uiFont, headingFont;

bool isKitchenMode = false;

// ==================== ПРОТОТИПЫ ФУНКЦИЙ ====================
void CreateHallControls(HWND hwnd);
void CreateKitchenControls(HWND hwnd);
void ShowInterface();
void RefreshTableList();
void RefreshMenuList();
void RefreshActiveOrdersList();
void RefreshKitchenOrdersList();
void RefreshKitchenLog();
void RefreshKitchenStats();
void RefreshOrderDetails(int orderId);
void RefreshRevenue();
void UpdateStatus(const string& message);
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

// ==================== ГЛАВНАЯ ФУНКЦИЯ ====================
int main(int argc, char** argv) {
    const bool checkCooking = argc == 3 && string(argv[1]) == "--check-cooking";
    try {
        dataManager.connect();
        if (checkCooking) {
            const auto* order = dataManager.getOrderById(stoi(argv[2]));
            return order && order->sent && order->currentCookingIndex >= 0 ? 0 : 2;
        }
    } catch (const exception& error) {
        if (checkCooking) return 1;
        MessageBoxW(nullptr, Wide(error.what()).c_str(), L"Restaurant POS ·PostgreSQL", MB_OK | MB_ICONERROR);
        return 1;
    }
    HINSTANCE hInstance = GetModuleHandle(NULL);

    WNDCLASS wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"RestaurantClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    RegisterClass(&wc);

    RECT workArea = {};
    int width = 1000;
    int height = 720;
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    if (SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0)) {
        const int workWidth = workArea.right - workArea.left;
        const int workHeight = workArea.bottom - workArea.top;
        width = min(width, workWidth);
        height = min(height, workHeight);
        x = workArea.left + (workWidth - width) / 2;
        y = workArea.top + (workHeight - height) / 2;
    }

    hMainWindow = CreateWindow(
        L"RestaurantClass",
        L"Restaurant POS ·Заказы",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
        x, y, width, height,
        NULL, NULL, hInstance, NULL
    );

    if (!hMainWindow) return 1;
    ShowWindow(hMainWindow, SW_SHOW);
    UpdateWindow(hMainWindow);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}

// ==================== СОЗДАНИЕ ЭЛЕМЕНТОВ ИНТЕРФЕЙСА ====================
HWND CreateControl(HWND parent, const char* type, const char* text,
                   DWORD style, int id = 0, HFONT font = nullptr) {
    HWND control = CreateWindowW(Wide(type).c_str(), Wide(text).c_str(), WS_CHILD | style,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        nullptr, nullptr);
    SendMessage(control, WM_SETFONT,
        reinterpret_cast<WPARAM>(font ? font : uiFont), FALSE);
    return control;
}

void CreateHallControls(HWND hwnd) {
    constexpr DWORD list = WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT;
    hHallTitle = CreateControl(hwnd, "STATIC", "Зал", 0, 0, headingFont);
    hSwitchToKitchenBtn = CreateControl(hwnd, "BUTTON", "Перейти на кухню", BS_PUSHBUTTON, 10);
    hTableLabel = CreateControl(hwnd, "STATIC", "Столы", 0);
    hTableList = CreateControl(hwnd, "LISTBOX", "", list | LBS_NOTIFY);
    hMenuLabel = CreateControl(hwnd, "STATIC", "Меню", 0);
    hMenuList = CreateControl(hwnd, "LISTBOX", "", list | LBS_NOTIFY);
    hCreateOrderBtn = CreateControl(hwnd, "BUTTON", "Создать заказ", BS_PUSHBUTTON, 1);
    hAddItemBtn = CreateControl(hwnd, "BUTTON", "Добавить блюдо", BS_PUSHBUTTON, 2);
    hSendToKitchenBtn = CreateControl(hwnd, "BUTTON", "Передать на кухню", BS_PUSHBUTTON, 4);
    hCompleteOrderBtn = CreateControl(hwnd, "BUTTON", "Завершить заказ", BS_PUSHBUTTON, 3);
    hActiveOrdersLabel = CreateControl(hwnd, "STATIC", "Активные заказы", 0);
    hActiveOrdersList = CreateControl(hwnd, "LISTBOX", "", list | LBS_NOTIFY);
    hOrderLabel = CreateControl(hwnd, "STATIC", "Детали заказа", 0);
    hOrderList = CreateControl(hwnd, "LISTBOX", "", list);
    hRevenueText = CreateControl(hwnd, "STATIC", "", SS_RIGHT);
    hStatusText = CreateControl(hwnd, "STATIC", "Статус: Готов к работе",
        SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS | SS_CENTERIMAGE | WS_VISIBLE);

    RefreshTableList();
    RefreshMenuList();
    RefreshActiveOrdersList();
    RefreshRevenue();
}

void CreateKitchenControls(HWND hwnd) {
    constexpr DWORD list = WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT;
    hKitchenTitle = CreateControl(hwnd, "STATIC", "Кухня", 0, 0, headingFont);
    hSwitchToHallBtn = CreateControl(hwnd, "BUTTON", "Вернуться в зал", BS_PUSHBUTTON, 11);
    hKitchenOrdersLabel = CreateControl(hwnd, "STATIC", "Заказы на кухне", 0);
    hKitchenOrdersList = CreateControl(hwnd, "LISTBOX", "", list | LBS_NOTIFY);
    hKitchenLogLabel = CreateControl(hwnd, "STATIC", "Журнал кухни", 0);
    hKitchenLogList = CreateControl(hwnd, "LISTBOX", "", list);
    hKitchenStatsLabel = CreateControl(hwnd, "STATIC", "Статистика кухни", 0);
    hKitchenStatsText = CreateControl(hwnd, "STATIC", "", 0);
    hKitchenStatsSecondary = CreateControl(hwnd, "STATIC", "", 0);
    hStartCookingBtn = CreateControl(hwnd, "BUTTON", "Начать следующее блюдо", BS_PUSHBUTTON, 5);
    hCompleteItemBtn = CreateControl(hwnd, "BUTTON", "Завершить текущее", BS_PUSHBUTTON, 6);
    hMarkServedBtn = CreateControl(hwnd, "BUTTON", "Подать готовое", BS_PUSHBUTTON, 7);
}

void LayoutButtons(initializer_list<HWND> buttons, int x, int y, int width, int gap) {
    const int count = static_cast<int>(buttons.size());
    const int usableWidth = width - (count - 1) * gap;
    int index = 0;
    for (HWND button : buttons) {
        const int offset = usableWidth * index / count;
        const int nextOffset = usableWidth * (index + 1) / count;
        MoveWindow(button, x + offset + index * gap, y, nextOffset - offset, 34, FALSE);
        ++index;
    }
}

void LayoutList(HWND label, HWND list, int x, int y, int width, int height) {
    MoveWindow(label, x, y, width, 20, FALSE);
    MoveWindow(list, x, y + 22, width, height - 22, FALSE);
}

void LayoutControls(HWND hwnd) {
    RECT client = {};
    GetClientRect(hwnd, &client);

    constexpr int margin = 20;
    constexpr int gap = 14;
    constexpr int contentTop = 73;
    const int contentWidth = client.right - 2 * margin;
    const int statusY = client.bottom - 34;
    if (contentWidth < 740 || statusY < 460) {
        return;
    }

    const int right = client.right - margin;
    const int buttonX = right - 174;
    const int refreshX = buttonX - 124;
    MoveWindow(hRefreshBtn, refreshX, 20, 112, 34, FALSE);
    MoveWindow(hHallTitle, margin, 17, 180, 39, FALSE);
    MoveWindow(hKitchenTitle, margin, 17, 180, 39, FALSE);
    MoveWindow(hSwitchToKitchenBtn, buttonX, 20, 174, 34, FALSE);
    MoveWindow(hSwitchToHallBtn, buttonX, 20, 174, 34, FALSE);
    MoveWindow(hRevenueText, 210, 31, refreshX - 227, 22, FALSE);
    MoveWindow(hStatusText, margin, statusY, contentWidth, 25, FALSE);

    const int hallFirstWidth = (contentWidth - gap) * 2 / 5;
    const int hallSecondX = margin + hallFirstWidth + gap;
    const int hallSecondWidth = right - hallSecondX;
    const int hallContentBottom = statusY - gap;
    const int actionHeight = 34;
    const int hallUpperHeight = (hallContentBottom - contentTop - actionHeight - 2 * gap) * 2 / 5;
    const int hallActionsY = contentTop + hallUpperHeight + gap;
    const int hallLowerY = hallActionsY + actionHeight + gap;
    const int hallLowerHeight = hallContentBottom - hallLowerY;

    LayoutList(hTableLabel, hTableList, margin, contentTop, hallFirstWidth, hallUpperHeight);
    LayoutList(hMenuLabel, hMenuList, hallSecondX, contentTop, hallSecondWidth, hallUpperHeight);
    LayoutButtons({hCreateOrderBtn, hAddItemBtn, hSendToKitchenBtn, hCompleteOrderBtn},
        margin, hallActionsY, contentWidth, gap);
    LayoutList(hActiveOrdersLabel, hActiveOrdersList, margin, hallLowerY, hallFirstWidth, hallLowerHeight);
    LayoutList(hOrderLabel, hOrderList, hallSecondX, hallLowerY, hallSecondWidth, hallLowerHeight);

    constexpr int statsHeight = 122;
    const int kitchenActionsY = statusY - gap - actionHeight;
    const int statsY = kitchenActionsY - gap - statsHeight;
    const int kitchenFirstWidth = (contentWidth - gap) / 2;
    const int kitchenSecondX = margin + kitchenFirstWidth + gap;
    const int kitchenListsHeight = statsY - gap - contentTop;
    LayoutList(hKitchenOrdersLabel, hKitchenOrdersList,
        margin, contentTop, kitchenFirstWidth, kitchenListsHeight);
    LayoutList(hKitchenLogLabel, hKitchenLogList,
        kitchenSecondX, contentTop, right - kitchenSecondX, kitchenListsHeight);
    MoveWindow(hKitchenStatsLabel, margin, statsY, contentWidth, 20, FALSE);
    MoveWindow(hKitchenStatsText, margin, statsY + 22, kitchenFirstWidth, statsHeight - 22, FALSE);
    MoveWindow(hKitchenStatsSecondary, kitchenSecondX, statsY + 22,
        right - kitchenSecondX, statsHeight - 22, FALSE);
    LayoutButtons({hStartCookingBtn, hCompleteItemBtn, hMarkServedBtn},
        margin, kitchenActionsY, contentWidth, gap);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void ShowInterface() {
    const HWND hall[] = {hHallTitle, hSwitchToKitchenBtn, hTableLabel, hTableList,
        hMenuLabel, hMenuList, hCreateOrderBtn, hAddItemBtn, hSendToKitchenBtn,
        hCompleteOrderBtn, hActiveOrdersLabel, hActiveOrdersList, hOrderLabel,
        hOrderList, hRevenueText};
    const HWND kitchen[] = {hKitchenTitle, hSwitchToHallBtn, hKitchenOrdersLabel,
        hKitchenOrdersList, hKitchenLogLabel, hKitchenLogList, hKitchenStatsLabel,
        hKitchenStatsText, hKitchenStatsSecondary, hStartCookingBtn, hCompleteItemBtn, hMarkServedBtn};

    for (HWND control : hall) {
        ShowWindow(control, isKitchenMode ? SW_HIDE : SW_SHOW);
    }
    for (HWND control : kitchen) {
        ShowWindow(control, isKitchenMode ? SW_SHOW : SW_HIDE);
    }
    if (isKitchenMode) {
        RefreshKitchenOrdersList();
        RefreshKitchenLog();
        RefreshKitchenStats();
    }
    SetText(hMainWindow, isKitchenMode ? "Restaurant POS ·Кухня" : "Restaurant POS ·Зал");
}

// ==================== ОБНОВЛЕНИЕ ИНТЕРФЕЙСА ====================
void RefreshTableList() {
    SendMessage(hTableList, LB_RESETCONTENT, 0, 0);
    auto tables = dataManager.getTables();
    for (const auto& table : tables) {
        string status = table.isOccupied ? "Занят" : "Свободен";
        string item = "Стол " + to_string(table.number) + " (" + to_string(table.capacity) + " пер.) - " + status;
        AddLine(hTableList, item);
    }
}

void RefreshMenuList() {
    SendMessage(hMenuList, LB_RESETCONTENT, 0, 0);
    auto menu = dataManager.getMenu();
    for (const auto& item : menu) {
        string listItem = item.name + " - " + Money(item.price);
        AddLine(hMenuList, listItem);
    }
}

void RefreshActiveOrdersList() {
    SendMessage(hActiveOrdersList, LB_RESETCONTENT, 0, 0);
    auto orders = dataManager.getActiveOrders();
    for (const auto& order : orders) {
        const string item = "#" + to_string(order.id) + " · Стол " + to_string(order.tableNumber) +
            " · " + order.status + " · " + Money(order.getTotal());
        AddLine(hActiveOrdersList, item);
    }
}

void RefreshKitchenOrdersList() {
    SendMessage(hKitchenOrdersList, LB_RESETCONTENT, 0, 0);
    auto orders = dataManager.getKitchenOrders();
    for (const auto& order : orders) {
        const string item = "#" + to_string(order.id) + " · Стол " + to_string(order.tableNumber) +
            " · " + order.status + " · Блюд: " + to_string(order.items.size());
        AddLine(hKitchenOrdersList, item);
    }
}

void RefreshKitchenLog() {
    SendMessage(hKitchenLogList, LB_RESETCONTENT, 0, 0);
    auto log = dataManager.getKitchenLog();
    for (const auto& entry : log) {
        AddLine(hKitchenLogList, entry);
    }
    int count = SendMessage(hKitchenLogList, LB_GETCOUNT, 0, 0);
    if (count > 0) {
        SendMessage(hKitchenLogList, LB_SETCURSEL, count - 1, 0);
    }
}

void RefreshKitchenStats() {
    const auto orders = dataManager.getKitchenOrders();
    int waiting = 0, cooking = 0, ready = 0, served = 0;
    for (const auto& order : orders) {
        for (const auto& item : order.items) {
            if (item.status == "В ожидании") ++waiting;
            else if (item.status == "Готовится") ++cooking;
            else if (item.status == "Готово") ++ready;
            else ++served;
        }
    }
    const string statsText = "Заказов закрыто за смену: " + to_string(dataManager.getClosedToday()) + "\n" +
        "Заказов на кухне: " + to_string(orders.size()) + "\n" +
        "Блюд готовится: " + to_string(cooking) + "\n" +
        "Блюд в ожидании: " + to_string(waiting);
    const string preparedText = "Блюд готово: " + to_string(ready) + "\n" +
        "Блюд подано: " + to_string(served) + "\n" +
        "Выручка за смену: " + Money(dataManager.getTotalRevenue());
    SetText(hKitchenStatsText, statsText);
    SetText(hKitchenStatsSecondary, preparedText);
}

void RefreshRevenue() {
    const string revenueText = "Выручка за смену: " + Money(dataManager.getTotalRevenue());
    SetText(hRevenueText, revenueText);
}

void RefreshOrderDetails(int orderId) {
    SendMessage(hOrderList, LB_RESETCONTENT, 0, 0);
    auto order = dataManager.getOrderById(orderId);
    if (order) {
        AddLine(hOrderList, "=== ДЕТАЛИ ЗАКАЗА ===");
        AddLine(hOrderList, ("Статус: " + order->status));

        // Показываем текущее готовящееся блюдо
        if (order->currentCookingIndex >= 0 && static_cast<size_t>(order->currentCookingIndex) < order->items.size()) {
            string cooking = "Сейчас готовится: " + order->items[order->currentCookingIndex].item.name;
            AddLine(hOrderList, cooking);
        }

        for (size_t i = 0; i < order->items.size(); i++) {
            const auto& orderItem = order->items[i];
            string prefix = (order->currentCookingIndex >= 0 && i == static_cast<size_t>(order->currentCookingIndex)) ? ">>> " : "";
            string listItem = prefix + orderItem.item.name + " - " +
                            Money(orderItem.item.price) + " [" + orderItem.status + "]";
            AddLine(hOrderList, listItem);
        }
        string total = "ИТОГО: " + Money(order->getTotal());
        AddLine(hOrderList, total);

        if (order->canBeCompleted()) {
            AddLine(hOrderList, "=== ЗАКАЗ МОЖНО ЗАВЕРШИТЬ ===");
        } else {
            AddLine(hOrderList, "=== НЕ ВСЕ БЛЮДА ПОДАНЫ ===");
        }
    }
}

void UpdateStatus(const string& message) {
    string status = "Статус: " + message;
    SetText(hStatusText, status);
}

// ==================== ОБРАБОТЧИК СОБЫТИЙ ====================
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE: {
            hMainWindow = hwnd;
            uiFont = CreateFontA(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
            if (!uiFont) uiFont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
            headingFont = CreateFontA(-28, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
            CreateHallControls(hwnd);
            CreateKitchenControls(hwnd);
            hRefreshBtn = CreateControl(hwnd, "BUTTON", "Обновить", BS_PUSHBUTTON | WS_VISIBLE, 12);
            LayoutControls(hwnd);
            ShowInterface();
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) LayoutControls(hwnd);
            return 0;

        case WM_GETMINMAXINFO: {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
            limits->ptMinTrackSize.x = 840;
            limits->ptMinTrackSize.y = 570;
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }

        case WM_COMMAND: {
            const int command = LOWORD(wParam);
            auto selected = [](HWND list) { return static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0)); };

            try {
                if (command == 10 || command == 11 || command == 12) {
                    dataManager.refresh();
                    if (command != 12) isKitchenMode = command == 10;
                    RefreshTableList();
                    RefreshMenuList();
                    RefreshActiveOrdersList();
                    RefreshOrderDetails(0);
                    RefreshRevenue();
                    ShowInterface();
                    UpdateStatus("Данные обновлены");
                    break;
                }

                bool changed = false;
                string message;
                int orderId = 0;
                if (command == 1) {
                    const int index = selected(hTableList);
                    const auto& tables = dataManager.getTables();
                    if (index < 0 || static_cast<size_t>(index) >= tables.size()) {
                        UpdateStatus("Выберите стол");
                        break;
                    }
                    changed = dataManager.createOrder(tables[index].number);
                    message = "Заказ создан";
                } else {
                    const auto orders = isKitchenMode ? dataManager.getKitchenOrders() : dataManager.getActiveOrders();
                    const int index = selected(isKitchenMode ? hKitchenOrdersList : hActiveOrdersList);
                    if (HIWORD(wParam) == LBN_SELCHANGE && reinterpret_cast<HWND>(lParam) == hActiveOrdersList) {
                        RefreshOrderDetails(index >= 0 && static_cast<size_t>(index) < orders.size()
                            ? orders[index].id : 0);
                        break;
                    }
                    if (command < 2 || command > 7) break;
                    if (index < 0 || static_cast<size_t>(index) >= orders.size()) {
                        UpdateStatus("Выберите заказ");
                        break;
                    }
                    const auto& order = orders[index];
                    orderId = order.id;
                    switch (command) {
                        case 2: {
                            const int menuIndex = selected(hMenuList);
                            const auto& menu = dataManager.getMenu();
                            if (menuIndex < 0 || static_cast<size_t>(menuIndex) >= menu.size()) {
                                UpdateStatus("Выберите блюдо");
                                return 0;
                            }
                            changed = dataManager.act(orderId, "add", menu[menuIndex].id);
                            message = "Блюдо добавлено";
                            break;
                        }
                        case 3: changed = dataManager.act(orderId, "close"); message = "Заказ закрыт"; break;
                        case 4: changed = dataManager.act(orderId, "send"); message = "Заказ передан на кухню"; break;
                        case 5: changed = dataManager.act(orderId, "start"); message = "Приготовление начато"; break;
                        case 6: changed = dataManager.act(orderId, "ready", order.itemWithStatus("Готовится")); message = "Блюдо готово"; break;
                        case 7: changed = dataManager.act(orderId, "serve", order.itemWithStatus("Готово")); message = "Блюдо подано"; break;
                    }
                }
                dataManager.reload();
                RefreshTableList();
                RefreshActiveOrdersList();
                RefreshKitchenOrdersList();
                RefreshKitchenLog();
                RefreshKitchenStats();
                RefreshRevenue();
                RefreshOrderDetails(orderId);
                const auto refreshed = isKitchenMode ? dataManager.getKitchenOrders() : dataManager.getActiveOrders();
                const auto entry = find_if(refreshed.begin(), refreshed.end(),
                    [orderId](const Order& order) { return order.id == orderId; });
                if (entry != refreshed.end()) {
                    SendMessageW(isKitchenMode ? hKitchenOrdersList : hActiveOrdersList,
                                 LB_SETCURSEL, entry - refreshed.begin(), 0);
                }
                UpdateStatus(changed ? message : "Операция недоступна для текущего состояния");
            } catch (const exception& error) {
                UpdateStatus("Ошибка PostgreSQL. Проверьте подключение и обновите данные.");
                MessageBoxW(hwnd, Wide(error.what()).c_str(), L"Ошибка PostgreSQL", MB_OK | MB_ICONERROR);
            }
            break;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            break;

        case WM_DESTROY:
            if (headingFont) DeleteObject(headingFont);
            if (uiFont != GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(uiFont);
            PostQuitMessage(0);
            break;

        default:
            return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}