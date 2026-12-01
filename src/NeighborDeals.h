#pragma once
#include "cIGZAllocatorService.h"
#include "cIGZUnknown.h"
#include "GZServPtrs.h"
#include <type_traits>

// The game's neighbours simulator and neighbour deals, which the pinned gzcom-dll doesn't have (newer gzcom-dll has them in the same order).
// The game finds each function by its position in this list, not by its name, so every function up to the last one we call must be
// listed in the game's order, even ones we never use (overloads included).

class cIGZDate;
class cISC4City;
class cISC4NeighborConnection;
class cISC4Occupant;
class cISC4RegionalCity;

// The game's linked list, so we can pass one to the game and read what it puts in.
// It is one pointer to a root node. The root's `next` is the first node and its `prev` is the last.
// The game adds and removes nodes with its own allocator, so this class uses the same one.
// It only has what reading a list the game fills in needs.
// When the values are pointers, each one holds a reference, which is released when the list goes away.
// We can't use the pinned gzcom-dll's cRZAutoRefCount for that: it has a virtual destructor, which makes it a different size.
template <typename T>
class SC4List
{
public:
	struct Node
	{
		Node* next;
		Node* prev;
		T value;
	};

	SC4List()
	{
		cIGZAllocatorServicePtr pAllocator;
		root = static_cast<Node*>(pAllocator->Allocate(sizeof(Node)));
		root->next = root;
		root->prev = root;
	}

	SC4List(const SC4List&) = delete;
	SC4List& operator=(const SC4List&) = delete;

	~SC4List()
	{
		cIGZAllocatorServicePtr pAllocator;
		Node* pNode = root->next;
		while (pNode != root)
		{
			Node* pNext = pNode->next;
			Release(pNode->value);
			pAllocator->Deallocate(pNode);
			pNode = pNext;
		}
		pAllocator->Deallocate(root);
	}

	// The game adds a reference for each value
	static void Release(T& value)
	{
		if constexpr (std::is_pointer_v<T>)
		{
			if (value)
			{
				value->Release();
			}
		}
		else
		{
			value.~T();
		}
	}

	// Calls `function` with each value
	template <typename Function>
	void ForEach(Function function) const
	{
		for (Node* pNode = root->next; pNode != root; pNode = pNode->next)
		{
			function(pNode->value);
		}
	}

private:
	Node* root;
};

class cISC4NeighborDeal : public cIGZUnknown
{
public:
	virtual void SetRegionCellOnCitySideOfConnection(int32_t x, int32_t z) = 0;
	virtual void GetRegionCellOnCitySideOfConnection(int32_t& x, int32_t& z) const = 0;
	virtual void SetRegionCellOnOtherSideOfConnection(int32_t x, int32_t z) = 0;
	virtual void GetRegionCellOnOtherSideOfConnection(int32_t& x, int32_t& z) const = 0;

	virtual cISC4RegionalCity* GetCityOnOtherSideOfConnection() const = 0;

	virtual int32_t GetType() const = 0;
	virtual void SetType(int32_t type) = 0;

	virtual int32_t GetAmount() const = 0;
	virtual void SetAmount(int32_t amount) = 0;
	virtual int32_t GetLastAmount() const = 0;
	virtual void SetLastAmount(int32_t amount) = 0;
	virtual int32_t GetLastIncAmount() const = 0;
	virtual void SetLastIncAmount(int32_t amount) = 0;
	virtual int32_t GetIncAmount() const = 0;
	virtual void SetIncAmount(int32_t amount) = 0;
	virtual int32_t GetIncAmount2() const = 0;
	virtual void SetIncAmount2(int32_t amount) = 0;
	virtual int32_t GetAmountUsed() const = 0;
	virtual void SetAmountUsed(int32_t amount) = 0;

	virtual int64_t GetCost() const = 0;
	virtual void UpdateCost() = 0;

	virtual void GetStartDate(cIGZDate& date) const = 0;
	virtual void SetStartDate(cIGZDate const& date) = 0;
	virtual void GetExpirationDate(cIGZDate& date) const = 0;
	virtual void SetExpirationDate(cIGZDate const& date) = 0;
	virtual void GetCurrentDate(cIGZDate& date) = 0;
	virtual void SetCurrentDate(cIGZDate const& date) = 0;
	virtual void GetSuspensionDate(cIGZDate& date) = 0;
	virtual void SetSuspensionDate(cIGZDate const& date) = 0;

	virtual void Copy(cISC4NeighborDeal const& copyFrom) = 0;
	virtual void UpdateState() = 0;
	virtual void Cancel() = 0;
	virtual bool Activate() = 0;

	virtual int32_t GetFlags() const = 0;
	virtual void SetFlags(int32_t flags, bool value) = 0;
	virtual bool CheckFlagsAnd(int32_t flags) const = 0;
	virtual bool CheckFlagsOr(int32_t flags) const = 0;

	// The copy is from the open city's side: if this deal is from the other city's, the cells swap and buying and selling swap
	virtual bool Clone(cISC4NeighborDeal** outCopy, bool silent) const = 0;
};

class cISC4NeighborsSimulator : public cIGZUnknown
{
public:
	virtual bool Init() = 0;
	virtual bool Shutdown() = 0;

	virtual bool RequestCreateConnection(uint32_t type, int32_t x, int32_t z, bool fromOther) = 0;
	virtual cISC4NeighborConnection* CreateConnection(uint32_t type, int32_t x, int32_t z, bool fromOther) = 0;
	virtual void DeleteConnection(uint32_t type, int32_t x, int32_t z) = 0;
	virtual void DeleteOccupantConnection(cISC4Occupant* pOccupant) = 0;
	virtual void DeleteAllConnectionsOfType(uint32_t type) = 0;

	virtual bool HasConnection(uint32_t type, int32_t x, int32_t z) const = 0;
	virtual cISC4NeighborConnection* FindConnection(uint32_t type, int32_t x, int32_t z) = 0;
	virtual cISC4RegionalCity* FindCityOnOtherSideOfConnection(int32_t x, int32_t z) = 0;
	virtual cISC4NeighborConnection* FindConnectionOnOtherSide(uint32_t type, int32_t x, int32_t z) = 0;
	virtual cISC4NeighborConnection* FindConnectionOnOtherSide(cISC4NeighborConnection* pConnection) = 0;
	virtual cISC4NeighborConnection* FindUnvisitedConnection(uint32_t type, cISC4RegionalCity const* pCity) = 0;

	virtual void GetAllConnections(SC4List<cISC4NeighborConnection*>& list) const = 0;
	virtual void GetConnectionsOfType(uint32_t type, SC4List<cISC4NeighborConnection*>& list) const = 0;
	virtual void GetConnectionsOfTypeToCity(uint32_t type, cISC4RegionalCity const* pCity, SC4List<cISC4NeighborConnection*>& list) const = 0;
	virtual void GetConnectionsToCity(cISC4RegionalCity const* pCity, SC4List<cISC4NeighborConnection*>& list) = 0;
	virtual void GetAdjacentCities(SC4List<cISC4RegionalCity*>& list, bool includeUnestablished) = 0;
	virtual void GetConnectedCities(SC4List<cISC4RegionalCity*>& list, bool includeUnestablished) = 0;
	virtual void GetAllConnectedCities(SC4List<cISC4RegionalCity*>& list, bool includeUnestablished) = 0;
	virtual cISC4NeighborConnection* FindConnectionSuitableForDeal(int32_t dealType, cISC4RegionalCity const* pCity) = 0;
	virtual bool ProposeDeal(int32_t dealType, cISC4RegionalCity* pCity, cISC4NeighborDeal** outDeal) = 0;
	virtual bool ProposeDeals(SC4List<cISC4NeighborDeal*>& deals, bool addToSim) = 0;
	virtual bool AddDeal(cISC4NeighborDeal* pDeal) = 0;
	virtual void SetUIDisableFlag(bool flag) = 0;
	virtual void FindDealsAll(SC4List<cISC4NeighborDeal*>& deals) = 0;
	virtual void FindDeals(int32_t dealType, SC4List<cISC4NeighborDeal*>& deals) = 0;
	virtual void FindDeals(int32_t dealType, cISC4RegionalCity* pCity, SC4List<cISC4NeighborDeal*>& deals) = 0;
	virtual void MarkDealsDirty() = 0;

	virtual int64_t GetTotalMonthlyNeighborDealIncome() = 0;
	virtual int64_t GetTotalMonthlyNeighborDealExpense() = 0;
	virtual void UpdateCommodityStats(cISC4City* pCity) = 0;
};
