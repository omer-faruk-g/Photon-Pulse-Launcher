package com.hybridengine;

import com.hybridengine.core.MobLodPolicy;

import net.minecraft.client.renderer.entity.state.ArmedEntityRenderState;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.client.renderer.entity.state.HumanoidRenderState;
import net.minecraft.client.renderer.entity.state.LivingEntityRenderState;
import net.minecraft.client.renderer.entity.state.PlayerRenderState;
import net.minecraft.world.item.ItemStack;

/** 7.5 mob LOD (EntityLodMixin) ve 7.8 paralel durum çıkarımı (ParallelExtract) ortak uygulaması. */
public final class MobLod {
    private MobLod() {}

    public static EntityRenderState apply(EntityRenderState state) {
        if (!HybridFlags.mobLod || !(state instanceof LivingEntityRenderState s) || state instanceof PlayerRenderState) return state;
        int cut = MobLodPolicy.cuts(state.distanceToCameraSq, HybridFlags.pressure);
        if (cut == 0) return state;
        if ((cut & MobLodPolicy.DETAIL) != 0) {
            s.headItem.clear();
            s.wornHeadType = null;
            s.wornHeadProfile = null;
            if (s instanceof ArmedEntityRenderState a) {
                a.rightHandItem.clear();
                a.leftHandItem.clear();
            }
            if (s instanceof HumanoidRenderState h) {
                h.headEquipment = ItemStack.EMPTY;
                h.chestEquipment = ItemStack.EMPTY;
                h.legsEquipment = ItemStack.EMPTY;
                h.feetEquipment = ItemStack.EMPTY;
            }
        }
        if ((cut & MobLodPolicy.NAME) != 0) state.nameTag = null;
        HybridFlags.mobLodCut++;
        return state;
    }
}
