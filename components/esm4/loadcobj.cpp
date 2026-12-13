#include "loadcobj.hpp"

#include "reader.hpp"
#include "recordreader.hpp"

namespace ESM4
{
    void ConstructibleObject::load(Reader& reader)
    {
        mId = reader.getFormIdFromHeader();
        mFlags = reader.hdr().record.flags;

        RecordReader in(reader, "COBJ");
        while (in.next())
        {
            switch (in.type())
            {
                case ESM::fourCC("EDID"):
                    in.string(mEditorId);
                    break;
                case ESM::fourCC("OBND"):
                    in.value(mBounds);
                    break;
                case ESM::fourCC("FULL"):
                    in.string(mFullName);
                    break;
                case ESM::fourCC("MODL"):
                    in.path(mModel);
                    break;
                case ESM::fourCC("MODT"):
                    in.bytes(mModelTextures);
                    break;
                case ESM::fourCC("MODS"):
                    in.alternateTextures(mModelAlternateTextures);
                    break;
                case ESM::fourCC("MODD"):
                case ESM::fourCC("MOSD"):
                    in.value(mModelFlags);
                    break;
                case ESM::fourCC("ICON"):
                    in.string(mIcon);
                    break;
                case ESM::fourCC("MICO"):
                    in.string(mSmallIcon);
                    break;
                case ESM::fourCC("SCRI"):
                    in.formId(mScriptId);
                    break;
                case ESM::fourCC("DATA"):
                    in.value(mData);
                    break;
                case ESM::fourCC("RNAM"):
                    in.formId(mRandomSound);
                    break;
                case ESM::fourCC("CNAM"):
                    in.formId(mCnam);
                    break;
                default:
                    if (!readDestructionSubRecord(in, mDestruction))
                    {
                        // The exe's loader passes over what it does not know (0x4F9A57)
                        std::vector<std::uint8_t> passedOver;
                        in.bytes(passedOver);
                    }
            }
        }
        in.finish();
    }
}
