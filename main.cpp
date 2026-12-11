#include <windows.h>
#include <commctrl.h>
#include <vector>
#include <string>
#include <sstream>
#include <algorithm>
#include <map>
#include <ctime>
#include <initializer_list>

#pragma comment(linker, "/subsystem:windows /entry:mainCRTStartup")
#pragma comment(lib, "comctl32.lib")

using namespace std;

// ==================== КЛАССЫ ДАННЫХ ====================
class MenuItem {
public:
    int id;
    string name;
    string category;
    double price;
    int prepTime;
    string kitchenNotes;

    MenuItem(int i = 0, string n = "", string cat = "", double p = 0.0, int time = 10, string notes = "")
        : id(i), name(n), category(cat), price(p), prepTime(time), kitchenNotes(notes) {}
};

class Table {
public:
    int number;
    int capacity;
    bool isOccupied;
    string location;

    Table(int num = 0, int cap = 4, string loc = "Зал")
        : number(num), capacity(cap), isOccupied(false), location(loc) {}
};

class OrderItem {
public:
    MenuItem item;
    string status;
    time_t startTime;
    time_t finishTime;
    string chefNotes;

    OrderItem(const MenuItem& menuItem)
        : item(menuItem), status("В ожидании"), startTime(0), finishTime(0), chefNotes("") {}
};

class Order {
public:
    int id;
    int tableNumber;
    vector<OrderItem> items;
    string status;
    time_t createdTime;
    time_t kitchenAcceptTime;
    string waiterNotes;
    int currentCookingIndex; // Новое поле: индекс текущего готовящегося блюда

    Order(int i = 0, int tableNum = 0)
        : id(i), tableNumber(tableNum), status("Новый"), createdTime(time(0)),
          kitchenAcceptTime(0), waiterNotes(""), currentCookingIndex(-1) {}

    double getTotal() const {
        double total = 0;
        for (const auto& orderItem : items) {
            total += orderItem.item.price;
        }
        return total;
    }

    void addItem(const MenuItem& item) {
        items.push_back(OrderItem(item));
    }

    bool isReady() const {
        for (const auto& orderItem : items) {
            if (orderItem.status != "Готово" && orderItem.status != "Подано") {
                return false;
            }
        }
        return true;
    }

    bool isServed() const {
        for (const auto& orderItem : items) {
            if (orderItem.status != "Подано") {
                return false;
            }
        }
        return true;
    }

    bool canBeCompleted() const {
        return isServed() && status != "Завершен";
    }

    // Новый метод: получение индекса следующего блюда для приготовления
    int getNextItemToCook() const {
        for (int i = 0; i < items.size(); i++) {
            if (items[i].status == "В ожидании") {
                return i;
            }
        }
        return -1; // Нет блюд для приготовления
    }

    // Новый метод: получение индекса следующего готового блюда для подачи
    int getNextItemToServe() const {
        for (int i = 0; i < items.size(); i++) {
            if (items[i].status == "Готово") {
                return i;
            }
        }
        return -1; // Нет готовых блюд
    }
};

// ==================== МОДУЛЬ КУХНИ И ФИНАНСОВ ====================
class KitchenManager {
private:
    vector<Order*> activeOrders;
    vector<string> kitchenLog;
    string currentChef;
    int ordersCompletedToday;
    double dailyRevenue;

public:
    KitchenManager() : ordersCompletedToday(0), dailyRevenue(0.0) {
        currentChef = "Шеф-повар Иванов";
        kitchenLog.push_back("Кухня запущена");
    }

    void acceptOrder(Order* order) {
        if (order && order->status == "Новый") {
            order->status = "Передан на кухню";
            order->kitchenAcceptTime = time(0);
            activeOrders.push_back(order);

            string logEntry = "Заказ #" + to_string(order->id) + " принят на кухню";
            kitchenLog.push_back(logEntry);
        }
    }

    void startCookingItem(Order* order, int itemIndex) {
        if (order && itemIndex >= 0 && itemIndex < order->items.size()) {
            order->items[itemIndex].status = "Готовится";
            order->items[itemIndex].startTime = time(0);
            order->status = "Готовится";
            order->currentCookingIndex = itemIndex;

            string logEntry = "Начато приготовление: " + order->items[itemIndex].item.name +
                            " (Заказ #" + to_string(order->id) + ")";
            kitchenLog.push_back(logEntry);
        }
    }

    // Новый метод: автоматический старт приготовления следующего блюда
    bool startNextItem(Order* order) {
        if (!order) return false;

        int nextIndex = order->getNextItemToCook();
        if (nextIndex >= 0) {
            startCookingItem(order, nextIndex);
            return true;
        }
        return false;
    }

    void completeItem(Order* order, int itemIndex, const string& chefNotes = "") {
        if (order && itemIndex >= 0 && itemIndex < order->items.size()) {
            order->items[itemIndex].status = "Готово";
            order->items[itemIndex].finishTime = time(0);
            order->items[itemIndex].chefNotes = chefNotes;
            order->currentCookingIndex = -1;

            string logEntry = "Готово: " + order->items[itemIndex].item.name +
                            " (Заказ #" + to_string(order->id) + ")";
            kitchenLog.push_back(logEntry);

            // Автоматически начинаем готовить следующее блюдо, если есть
            if (startNextItem(order)) {
                logEntry = "Автоматически начато следующее блюдо (Заказ #" + to_string(order->id) + ")";
                kitchenLog.push_back(logEntry);
            }

            if (order->isReady()) {
                order->status = "Готов";
                string completeLog = "Заказ #" + to_string(order->id) + " полностью готов";
                kitchenLog.push_back(completeLog);
            }
        }
    }

    void markItemServed(Order* order, int itemIndex) {
        if (order && itemIndex >= 0 && itemIndex < order->items.size()) {
            order->items[itemIndex].status = "Подано";

            string logEntry = "Подано: " + order->items[itemIndex].item.name +
                            " (Заказ #" + to_string(order->id) + ")";
            kitchenLog.push_back(logEntry);

            bool allServed = true;
            for (const auto& item : order->items) {
                if (item.status != "Подано") {
                    allServed = false;
                    break;
                }
            }

            if (allServed) {
                order->status = "Подано";
                string serveLog = "Заказ #" + to_string(order->id) + " полностью подан";
                kitchenLog.push_back(serveLog);

                // Добавляем в выручку при полной подаче заказа
                dailyRevenue += order->getTotal();

                auto it = find(activeOrders.begin(), activeOrders.end(), order);
                if (it != activeOrders.end()) {
                    activeOrders.erase(it);
                    ordersCompletedToday++;
                }
            }
        }
    }

    // Новый метод: автоматическая подача следующего готового блюда
    bool serveNextItem(Order* order) {
        if (!order) return false;

        int nextIndex = order->getNextItemToServe();
        if (nextIndex >= 0) {
            markItemServed(order, nextIndex);
            return true;
        }
        return false;
    }

    vector<Order*> getActiveKitchenOrders() const {
        return activeOrders;
    }

    vector<string> getKitchenLog(int maxEntries = 20) const {
        if (kitchenLog.size() <= maxEntries) {
            return kitchenLog;
        }
        return vector<string>(kitchenLog.end() - maxEntries, kitchenLog.end());
    }

    map<string, double> getKitchenStatistics() const {
        map<string, double> stats;
        stats["orders_completed_today"] = ordersCompletedToday;
        stats["active_orders"] = activeOrders.size();
        stats["daily_revenue"] = dailyRevenue;

        int cookingItems = 0;
        int waitingItems = 0;
        int readyItems = 0;
        int servedItems = 0;

        for (const auto& order : activeOrders) {
            for (const auto& item : order->items) {
                if (item.status == "Готовится") cookingItems++;
                if (item.status == "В ожидании") waitingItems++;
                if (item.status == "Готово") readyItems++;
                if (item.status == "Подано") servedItems++;
            }
        }

        stats["items_cooking"] = cookingItems;
        stats["items_waiting"] = waitingItems;
        stats["items_ready"] = readyItems;
        stats["items_served"] = servedItems;

        return stats;
    }

    double getDailyRevenue() const {
        return dailyRevenue;
    }
};

// ==================== ОСНОВНОЙ МЕНЕДЖЕР ДАННЫХ ====================
class DataManager {
private:
    vector<Table> tables;
    vector<MenuItem> menu;
    vector<Order> orders;
    int nextOrderId;
    KitchenManager kitchen;

public:
    DataManager() : nextOrderId(1) {
        initializeData();
    }

    void initializeData() {
        tables.push_back(Table(1, 4, "Основной зал"));
        tables.push_back(Table(2, 2, "Основной зал"));
        tables.push_back(Table(3, 6, "VIP зал"));
        tables.push_back(Table(4, 4, "Терраса"));

        menu.push_back(MenuItem(1, "Пицца Маргарита", "Основные блюда", 450, 15, "Печь 250°C"));
        menu.push_back(MenuItem(2, "Салат Цезарь", "Салаты", 320, 5, "Соус цезарь"));
        menu.push_back(MenuItem(3, "Стейк Рибай", "Основные блюда", 890, 12, "Medium rare"));
        menu.push_back(MenuItem(4, "Тирамису", "Десерты", 280, 2, "Охлажденный"));
        menu.push_back(MenuItem(5, "Кола", "Напитки", 120, 1, "Со льдом"));
        menu.push_back(MenuItem(6, "Кофе Латте", "Напитки", 180, 3, "Двойной эспрессо"));
    }

    vector<Table> getTables() const { return tables; }
    vector<MenuItem> getMenu() const { return menu; }
    vector<Order> getOrders() const { return orders; }
    KitchenManager& getKitchen() { return kitchen; }

    Table* getTableByNumber(int number) {
        for (auto& table : tables) {
            if (table.number == number) return &table;
        }
        return nullptr;
    }

    MenuItem* getItemById(int id) {
        for (auto& item : menu) {
            if (item.id == id) return &item;
        }
        return nullptr;
    }

    Order* getOrderById(int id) {
        for (auto& order : orders) {
            if (order.id == id) return &order;
        }
        return nullptr;
    }

    int createOrder(int tableNumber, const string& waiterNotes = "") {
        Order newOrder(nextOrderId++, tableNumber);
        newOrder.waiterNotes = waiterNotes;
        orders.push_back(newOrder);

        Table* table = getTableByNumber(tableNumber);
        if (table) table->isOccupied = true;

        return newOrder.id;
    }

    void addItemToOrder(int orderId, int itemId) {
        Order* order = getOrderById(orderId);
        MenuItem* item = getItemById(itemId);

        if (order && item) {
            order->addItem(*item);
        }
    }

    void sendOrderToKitchen(int orderId) {
        Order* order = getOrderById(orderId);
        if (order && order->status == "Новый") {
            kitchen.acceptOrder(order);
            // Автоматически начинаем готовить первое блюдо
            kitchen.startNextItem(order);
        }
    }

    bool completeOrder(int orderId) {
        Order* order = getOrderById(orderId);
        if (order && order->canBeCompleted()) {
            order->status = "Завершен";
            Table* table = getTableByNumber(order->tableNumber);
            if (table) table->isOccupied = false;
            return true;
        }
        return false;
    }

    vector<Order> getActiveOrders() const {
        vector<Order> active;
        for (const auto& order : orders) {
            if (order.status != "Завершен") {
                active.push_back(order);
            }
        }
        return active;
    }

    vector<Order> getKitchenOrders() const {
        vector<Order> kitchenOrders;
        for (const auto& order : orders) {
            if (order.status == "Передан на кухню" || order.status == "Готовится" || order.status == "Готов" || order.status == "Подано") {
                kitchenOrders.push_back(order);
            }
        }
        return kitchenOrders;
    }

    double getTotalRevenue() const {
        return kitchen.getDailyRevenue();
    }
};

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ ====================
DataManager dataManager;
HWND hMainWindow;

HWND hTableList, hMenuList, hOrderList, hActiveOrdersList;
HWND hCreateOrderBtn, hAddItemBtn, hCompleteOrderBtn, hSendToKitchenBtn;
HWND hStatusText, hSwitchToKitchenBtn, hRevenueText;

HWND hKitchenOrdersList, hKitchenLogList, hKitchenStatsText, hKitchenStatsSecondary;
HWND hStartCookingBtn, hCompleteItemBtn, hMarkServedBtn;
HWND hSwitchToHallBtn;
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
void UpdateKitchenStatus(const string& message);
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

// ==================== ГЛАВНАЯ ФУНКЦИЯ ====================
int main() {
    HINSTANCE hInstance = GetModuleHandle(NULL);

    WNDCLASS wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = "RestaurantClass";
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
        "RestaurantClass",
        "Ресторан: Управление заказами",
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
    HWND control = CreateWindowA(type, text, WS_CHILD | style,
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
    MoveWindow(hHallTitle, margin, 17, 180, 39, FALSE);
    MoveWindow(hKitchenTitle, margin, 17, 180, 39, FALSE);
    MoveWindow(hSwitchToKitchenBtn, buttonX, 20, 174, 34, FALSE);
    MoveWindow(hSwitchToHallBtn, buttonX, 20, 174, 34, FALSE);
    MoveWindow(hRevenueText, 210, 31, buttonX - 227, 22, FALSE);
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
    SetWindowTextA(hMainWindow, isKitchenMode
        ? "Ресторан: Управление заказами - Кухня"
        : "Ресторан: Управление заказами - Зал");
}

// ==================== ОБНОВЛЕНИЕ ИНТЕРФЕЙСА ====================
void RefreshTableList() {
    SendMessage(hTableList, LB_RESETCONTENT, 0, 0);
    auto tables = dataManager.getTables();
    for (const auto& table : tables) {
        string status = table.isOccupied ? "Занят" : "Свободен";
        string item = "Стол " + to_string(table.number) + " (" + to_string(table.capacity) + " пер.) - " + status;
        SendMessageA(hTableList, LB_ADDSTRING, 0, (LPARAM)item.c_str());
    }
}

void RefreshMenuList() {
    SendMessage(hMenuList, LB_RESETCONTENT, 0, 0);
    auto menu = dataManager.getMenu();
    for (const auto& item : menu) {
        string listItem = item.name + " - " + to_string((int)item.price) + " руб. (" + to_string(item.prepTime) + " мин)";
        SendMessageA(hMenuList, LB_ADDSTRING, 0, (LPARAM)listItem.c_str());
    }
}

void RefreshActiveOrdersList() {
    SendMessage(hActiveOrdersList, LB_RESETCONTENT, 0, 0);
    auto orders = dataManager.getActiveOrders();
    for (const auto& order : orders) {
        string canComplete = order.canBeCompleted() ? " [МОЖНО ЗАВЕРШИТЬ]" : "";
        string item = "Заказ #" + to_string(order.id) + " | Стол: " + to_string(order.tableNumber) +
                     " | Статус: " + order.status + " | Сумма: " + to_string((int)order.getTotal()) + " руб." + canComplete;
        SendMessageA(hActiveOrdersList, LB_ADDSTRING, 0, (LPARAM)item.c_str());
    }
}

void RefreshKitchenOrdersList() {
    SendMessage(hKitchenOrdersList, LB_RESETCONTENT, 0, 0);
    auto orders = dataManager.getKitchenOrders();
    for (const auto& order : orders) {
        int cooking = 0, waiting = 0, ready = 0, served = 0;
        for (const auto& item : order.items) {
            if (item.status == "Готовится") cooking++;
            if (item.status == "В ожидании") waiting++;
            if (item.status == "Готово") ready++;
            if (item.status == "Подано") served++;
        }

        string item = "Заказ #" + to_string(order.id) + " | Стол: " + to_string(order.tableNumber) +
                     " | " + order.status + " | " + to_string(order.items.size()) + " блюд " +
                     "(Ожидание: " + to_string(waiting) + ", Готовится: " + to_string(cooking) +
                     ", Готово: " + to_string(ready) + ", Подано: " + to_string(served) + ")";
        SendMessageA(hKitchenOrdersList, LB_ADDSTRING, 0, (LPARAM)item.c_str());
    }
}

void RefreshKitchenLog() {
    SendMessage(hKitchenLogList, LB_RESETCONTENT, 0, 0);
    auto log = dataManager.getKitchen().getKitchenLog();
    for (const auto& entry : log) {
        SendMessageA(hKitchenLogList, LB_ADDSTRING, 0, (LPARAM)entry.c_str());
    }
    int count = SendMessage(hKitchenLogList, LB_GETCOUNT, 0, 0);
    if (count > 0) {
        SendMessage(hKitchenLogList, LB_SETCURSEL, count - 1, 0);
    }
}

void RefreshKitchenStats() {
    auto stats = dataManager.getKitchen().getKitchenStatistics();
    string statsText = "Заказов завершено сегодня: " + to_string((int)stats["orders_completed_today"]) + "\n" +
                      "Активных заказов: " + to_string((int)stats["active_orders"]) + "\n" +
                      "Блюд готовится: " + to_string((int)stats["items_cooking"]) + "\n" +
                      "Блюд в ожидании: " + to_string((int)stats["items_waiting"]);
    string preparedText = "Блюд готово: " + to_string((int)stats["items_ready"]) + "\n" +
                      "Блюд подано: " + to_string((int)stats["items_served"]) + "\n" +
                      "Выручка за день: " + to_string((int)stats["daily_revenue"]) + " руб.";
    SetWindowTextA(hKitchenStatsText, statsText.c_str());
    SetWindowTextA(hKitchenStatsSecondary, preparedText.c_str());
}

void RefreshRevenue() {
    double revenue = dataManager.getTotalRevenue();
    string revenueText = "Выручка за день: " + to_string((int)revenue) + " руб.";
    SetWindowTextA(hRevenueText, revenueText.c_str());
}

void RefreshOrderDetails(int orderId) {
    SendMessage(hOrderList, LB_RESETCONTENT, 0, 0);
    auto order = dataManager.getOrderById(orderId);
    if (order) {
        SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)"=== ДЕТАЛИ ЗАКАЗА ===");
        SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)("Статус: " + order->status).c_str());

        // Показываем текущее готовящееся блюдо
        if (order->currentCookingIndex >= 0 && order->currentCookingIndex < order->items.size()) {
            string cooking = "Сейчас готовится: " + order->items[order->currentCookingIndex].item.name;
            SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)cooking.c_str());
        }

        for (int i = 0; i < order->items.size(); i++) {
            const auto& orderItem = order->items[i];
            string prefix = (i == order->currentCookingIndex) ? ">>> " : "";
            string listItem = prefix + orderItem.item.name + " - " +
                            to_string((int)orderItem.item.price) + " руб. [" + orderItem.status + "]";
            SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)listItem.c_str());
        }
        string total = "ИТОГО: " + to_string((int)order->getTotal()) + " руб.";
        SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)total.c_str());

        if (order->canBeCompleted()) {
            SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)"=== ЗАКАЗ МОЖНО ЗАВЕРШИТЬ ===");
        } else {
            SendMessageA(hOrderList, LB_ADDSTRING, 0, (LPARAM)"=== НЕ ВСЕ БЛЮДА ПОДАНЫ ===");
        }
    }
}

void UpdateStatus(const string& message) {
    string status = "Статус: " + message;
    SetWindowTextA(hStatusText, status.c_str());
}

void UpdateKitchenStatus(const string& message) {
    string status = "Кухня: " + message;
    UpdateStatus(status);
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
            int cmd = LOWORD(wParam);

            if (cmd == 10) {
                isKitchenMode = true;
                ShowInterface();
                break;
            }
            else if (cmd == 11) {
                isKitchenMode = false;
                ShowInterface();
                break;
            }

            if (!isKitchenMode) {
                if (cmd == 1) {
                    int tableIndex = SendMessage(hTableList, LB_GETCURSEL, 0, 0);
                    if (tableIndex >= 0) {
                        auto tables = dataManager.getTables();
                        if (tableIndex < tables.size() && !tables[tableIndex].isOccupied) {
                            int orderId = dataManager.createOrder(tables[tableIndex].number);
                            RefreshTableList();
                            RefreshActiveOrdersList();
                            UpdateStatus("Создан новый заказ для стола " + to_string(tables[tableIndex].number));
                        }
                    }
                }
                else if (cmd == 2) {
                    int orderIndex = SendMessage(hActiveOrdersList, LB_GETCURSEL, 0, 0);
                    int menuIndex = SendMessage(hMenuList, LB_GETCURSEL, 0, 0);

                    if (orderIndex >= 0 && menuIndex >= 0) {
                        auto orders = dataManager.getActiveOrders();
                        auto menu = dataManager.getMenu();

                        if (orderIndex < orders.size() && menuIndex < menu.size()) {
                            dataManager.addItemToOrder(orders[orderIndex].id, menu[menuIndex].id);
                            RefreshActiveOrdersList();
                            RefreshOrderDetails(orders[orderIndex].id);
                            UpdateStatus("Добавлено блюдо в заказ");
                        }
                    }
                }
                else if (cmd == 3) {
                    int orderIndex = SendMessage(hActiveOrdersList, LB_GETCURSEL, 0, 0);
                    if (orderIndex >= 0) {
                        auto orders = dataManager.getActiveOrders();
                        if (orderIndex < orders.size()) {
                            if (dataManager.completeOrder(orders[orderIndex].id)) {
                                RefreshTableList();
                                RefreshActiveOrdersList();
                                RefreshRevenue();
                                SendMessage(hOrderList, LB_RESETCONTENT, 0, 0);
                                UpdateStatus("Заказ завершен");
                            } else {
                                UpdateStatus("Ошибка: не все блюда поданы!");
                            }
                        }
                    }
                }
                else if (cmd == 4) {
                    int orderIndex = SendMessage(hActiveOrdersList, LB_GETCURSEL, 0, 0);
                    if (orderIndex >= 0) {
                        auto orders = dataManager.getActiveOrders();
                        if (orderIndex < orders.size()) {
                            dataManager.sendOrderToKitchen(orders[orderIndex].id);
                            RefreshActiveOrdersList();
                            RefreshKitchenOrdersList();
                            RefreshKitchenLog();
                            UpdateStatus("Заказ передан на кухню");
                        }
                    }
                }
                else if (HIWORD(wParam) == LBN_SELCHANGE) {
                    if ((HWND)lParam == hActiveOrdersList) {
                        int orderIndex = SendMessage(hActiveOrdersList, LB_GETCURSEL, 0, 0);
                        if (orderIndex >= 0) {
                            auto orders = dataManager.getActiveOrders();
                            if (orderIndex < orders.size()) {
                                RefreshOrderDetails(orders[orderIndex].id);
                            }
                        }
                    }
                }
            } else {
                if (cmd == 5) {
                    int orderIndex = SendMessage(hKitchenOrdersList, LB_GETCURSEL, 0, 0);
                    if (orderIndex >= 0) {
                        auto orders = dataManager.getKitchenOrders();
                        if (orderIndex < orders.size()) {
                            Order* order = dataManager.getOrderById(orders[orderIndex].id);
                            if (order) {
                                if (dataManager.getKitchen().startNextItem(order)) {
                                    RefreshKitchenOrdersList();
                                    RefreshKitchenLog();
                                    RefreshKitchenStats();
                                    UpdateKitchenStatus("Начато приготовление следующего блюда");
                                } else {
                                    UpdateKitchenStatus("Нет блюд для приготовления");
                                }
                            }
                        }
                    }
                }
                else if (cmd == 6) {
                    int orderIndex = SendMessage(hKitchenOrdersList, LB_GETCURSEL, 0, 0);
                    if (orderIndex >= 0) {
                        auto orders = dataManager.getKitchenOrders();
                        if (orderIndex < orders.size()) {
                            Order* order = dataManager.getOrderById(orders[orderIndex].id);
                            if (order) {
                                // Завершаем текущее готовящееся блюдо
                                if (order->currentCookingIndex >= 0 &&
                                    order->currentCookingIndex < order->items.size()) {
                                    dataManager.getKitchen().completeItem(order,
                                        order->currentCookingIndex,
                                        "Отлично приготовлено!");
                                    RefreshKitchenOrdersList();
                                    RefreshKitchenLog();
                                    RefreshKitchenStats();
                                    RefreshActiveOrdersList();
                                    UpdateKitchenStatus("Блюдо готово");
                                } else {
                                    // Ищем первое блюдо "Готовится"
                                    for (int i = 0; i < order->items.size(); i++) {
                                        if (order->items[i].status == "Готовится") {
                                            dataManager.getKitchen().completeItem(order, i,
                                                "Отлично приготовлено!");
                                            RefreshKitchenOrdersList();
                                            RefreshKitchenLog();
                                            RefreshKitchenStats();
                                            RefreshActiveOrdersList();
                                            UpdateKitchenStatus("Блюдо готово");
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                else if (cmd == 7) {
                    int orderIndex = SendMessage(hKitchenOrdersList, LB_GETCURSEL, 0, 0);
                    if (orderIndex >= 0) {
                        auto orders = dataManager.getKitchenOrders();
                        if (orderIndex < orders.size()) {
                            Order* order = dataManager.getOrderById(orders[orderIndex].id);
                            if (order) {
                                if (dataManager.getKitchen().serveNextItem(order)) {
                                    RefreshKitchenOrdersList();
                                    RefreshKitchenLog();
                                    RefreshKitchenStats();
                                    RefreshActiveOrdersList();
                                    RefreshRevenue();
                                    UpdateKitchenStatus("Блюдо подано");
                                } else {
                                    UpdateKitchenStatus("Нет готовых блюд для подачи");
                                }
                            }
                        }
                    }
                }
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