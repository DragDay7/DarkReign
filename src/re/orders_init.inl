order_state() = 0;
if (orders_initialized()) return 0;
pending_orders() = {};
order_queue() = {};
order_free() = nullptr;
for (int team = 0; team < 9; ++team) {
    Units_ListInit(&interpreted_selection()[team]);
    Units_ListInit(&cycle_selection()[team]);
}
Units_ListInit(&previous_selection());
orders_initialized() = 1;
return 1;
