PlayerCharacter* player;
FormID playerID;
static std::unordered_map<FormID, std::vector<TESBoundObject*>> map;
static std::unordered_map<TESBoundObject*, std::vector<TESBoundObject*>> dropMap;
static std::mt19937 rng{std::random_device{}()};
bool bProcessing;

void MaybeReplaceDroppedRef() {
    auto& data = player->GetPlayerRuntimeData();
    auto& drops = data.droppedRefList;
    for (auto it = drops.begin(); it != drops.end(); ++it) {
        auto& value = *it;
        TESObjectREFR* ref = value.get().get();
        if (!ref || ref->IsDeleted()) continue;
        auto base = ref->GetBaseObject();
        if (!base) continue;
        auto lookup = dropMap.find(base);
        if (lookup != dropMap.end()) {
            std::uniform_int_distribution<std::size_t> dist(0, lookup->second.size() - 1);
            auto& item = lookup->second[dist(rng)];
            auto newRef = player->PlaceObjectAtMe(item, false);
            if (newRef) { // spawn failure possible?
                newRef.get()->extraList.SetCount(ref->extraList.GetCount());
                newRef.get()->MoveTo(ref);
                ref->Disable();
                ref->SetDelete(true);
            }
        }
    }
}

class EventHandler : public BSTEventSink<TESContainerChangedEvent> {
    BSEventNotifyControl ProcessEvent(const TESContainerChangedEvent* event, BSTEventSource<TESContainerChangedEvent>*) {
        if (!event || bProcessing) return BSEventNotifyControl::kContinue;
        if (event->newContainer == playerID) {
            auto lookup = map.find(event->baseObj);
            if (lookup != map.end()) {
                bProcessing = true;
                player->RemoveItem(lookup->second[1], event->itemCount, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                player->AddObjectToContainer(lookup->second[0], nullptr, event->itemCount, nullptr);
                bProcessing = false;
            }
        } else if (event->oldContainer == playerID) {
            if (event->reference) {
                SKSE::GetTaskInterface()->AddTask(MaybeReplaceDroppedRef);
            }
        }
        return BSEventNotifyControl::kContinue;
    }
};

// @todo: add support for Form IDs
TESBoundObject* GetForm(std::string_view value) { return TESForm::LookupByEditorID<TESBoundObject>(value); }

void ParseJson(json j) {
    for (auto& [canonical, variant] : j.items()) {
        auto* canonicalForm = GetForm(canonical);
        if (!canonicalForm) continue;
        if (variant.is_string()) {
            auto* variantForm = GetForm(variant);
            if (variantForm) map[variantForm->GetFormID()] = std::vector{canonicalForm, variantForm};
        } else if (variant.is_array()) {
            for (const auto& item : variant) {
                auto* variantForm = GetForm(item.get<std::string>());
                if (variantForm) map[variantForm->GetFormID()] = std::vector{canonicalForm, variantForm};
            }
        }
    }
}

void DoTheMap() {
    const std::filesystem::path dir = "Data/SKSE/Plugins/InventorySwap";
    if (!std::filesystem::exists(dir)) {
        return;
    }
    for (auto& datafile : std::filesystem::directory_iterator(dir)) {
        if (datafile.path().extension() != ".json") continue;
        std::ifstream file(datafile.path());
        if (!file.is_open()) continue;

        json j = json::parse(file, nullptr, false);
        if (j.is_discarded()) continue;
        // one-to-one map of variant => canonical
        ParseJson(j);
    }
}

void DoTheDropMap() {
    for (auto& item : map) {
        // one-to-many map of canonical => [variants]
        std::vector<TESBoundObject*>& list = dropMap[item.second[0]];
        list.emplace_back(item.second[1]);
    }
}

void Setup() {
    DoTheMap();
    if (!map.empty()) {
        DoTheDropMap();
        player = PlayerCharacter::GetSingleton();
        playerID = player->formID;
        static EventHandler g_EventHandler;
        ScriptEventSourceHolder::GetSingleton()->AddEventSink(&g_EventHandler);
    }
}

SKSEPluginLoad(const SKSE::LoadInterface *skse) {
    SKSE::Init(skse);

    SKSE::GetMessagingInterface()->RegisterListener([](SKSE::MessagingInterface::Message *message) {
        if (message->type == SKSE::MessagingInterface::kDataLoaded) Setup();
    });

    return true;
}