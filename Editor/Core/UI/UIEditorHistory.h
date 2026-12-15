#pragma once
#include "UI/UIAsset.h"
#include <deque>
#include <utility>

// Authoring-only snapshots. Continuous drags/inspector edits are coalesced.
class UIEditorHistory
{
public:
    void Reset(const CrashOut::UIAsset& asset,uint32_t selection=0)
    {
        undo.clear();redo.clear();current={asset,selection};saved=asset;continuous=false;
    }
    void Observe(const CrashOut::UIAsset& asset,uint32_t selection,bool editing)
    {
        if(asset!=current.asset)
        {
            if(!continuous)Push(undo,current);
            redo.clear();current={asset,selection};continuous=editing;
        }
        else
        {
            current.selection=selection;
            if(!editing)continuous=false;
        }
    }
    void MarkSaved(const CrashOut::UIAsset& asset){saved=asset;continuous=false;}
    bool Dirty(const CrashOut::UIAsset& asset)const{return asset!=saved;}
    bool CanUndo()const{return !undo.empty();}
    bool CanRedo()const{return !redo.empty();}
    bool Undo(CrashOut::UIAsset& asset,uint32_t& selection){return Restore(undo,redo,asset,selection);}
    bool Redo(CrashOut::UIAsset& asset,uint32_t& selection){return Restore(redo,undo,asset,selection);}
private:
    struct Snapshot{CrashOut::UIAsset asset;uint32_t selection=0;};
    std::deque<Snapshot> undo,redo;
    Snapshot current;
    CrashOut::UIAsset saved;
    bool continuous=false;
    static void Push(std::deque<Snapshot>& stack,const Snapshot& snap)
    {if(stack.size()>=64)stack.pop_front();stack.push_back(snap);}
    bool Restore(std::deque<Snapshot>& from,std::deque<Snapshot>& to,CrashOut::UIAsset& asset,uint32_t& selection)
    {
        if(from.empty())return false;
        Push(to,current);current=std::move(from.back());from.pop_back();
        asset=current.asset;selection=current.selection;continuous=false;return true;
    }
};
