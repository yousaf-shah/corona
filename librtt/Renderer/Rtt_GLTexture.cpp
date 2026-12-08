//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Config.h"

#include "Renderer/Rtt_GLTexture.h"

#include "Renderer/Rtt_GL.h"
#include "Renderer/Rtt_Texture.h"
#include "Core/Rtt_Assert.h"

#include "Rtt_Profiling.h"

#include <stdio.h>
#include <string.h>

// ----------------------------------------------------------------------------

#define ENABLE_DEBUG_PRINT    0

#if ENABLE_DEBUG_PRINT
    #define DEBUG_PRINT( ... ) Rtt_LogException( __VA_ARGS__ );
#else
    #define DEBUG_PRINT( ... )
#endif


#if !defined(Rtt_OPENGLES) && !defined(GL_ABGR_EXT)
#define GL_ABGR_EXT 0x8000
#endif
// ----------------------------------------------------------------------------

namespace /*anonymous*/
{
    using namespace Rtt;

    void getFormatTokens( Texture::Format format, GLint& internalFormat, GLenum& sourceFormat, GLenum& sourceType )
    {
        switch( format )
        {
            case Texture::kAlpha:        internalFormat = GL_ALPHA;        sourceFormat = GL_ALPHA;        sourceType = GL_UNSIGNED_BYTE; break;
#if defined( Rtt_MetalANGLE)
            case Texture::kLuminance:   internalFormat = GL_RED_EXT;    sourceFormat = GL_RED_EXT;        sourceType = GL_UNSIGNED_BYTE; break;
#else
            case Texture::kLuminance:    internalFormat = GL_LUMINANCE;    sourceFormat = GL_LUMINANCE;    sourceType = GL_UNSIGNED_BYTE; break;
#endif
            case Texture::kRGB:            internalFormat = GL_RGB;        sourceFormat = GL_RGB;            sourceType = GL_UNSIGNED_BYTE; break;
            case Texture::kRGBA:        internalFormat = GL_RGBA;        sourceFormat = GL_RGBA;            sourceType = GL_UNSIGNED_BYTE; break;
#if defined( Rtt_WIN_PHONE_ENV )
            case Texture::kBGRA:        internalFormat = GL_BGRA_EXT;    sourceFormat = GL_BGRA_EXT;        sourceType = GL_UNSIGNED_BYTE; break;
#elif !defined( Rtt_OPENGLES )
            case Texture::kARGB:        internalFormat = GL_RGBA8;        sourceFormat = GL_BGRA;            sourceType = GL_UNSIGNED_INT_8_8_8_8_REV; break;
            case Texture::kBGRA:        internalFormat = GL_RGBA8;        sourceFormat = GL_BGRA;            sourceType = GL_UNSIGNED_INT_8_8_8_8; break;
            #ifdef GL_ABGR_EXT
            case Texture::kABGR:
                internalFormat = GL_ABGR_EXT;
                sourceFormat = GL_ABGR_EXT;
                sourceType = GL_UNSIGNED_BYTE;
                break;
            #endif
#else
            // NOTE: These are not available on OpenGL-ES
            // case Texture::kARGB:        internalFormat = GL_RGBA;        sourceFormat = GL_RGBA;            sourceType = GL_UNSIGNED_BYTE; break;
            // case Texture::kBGRA:        internalFormat = GL_RGBA;        sourceFormat = GL_RGBA;            sourceType = GL_UNSIGNED_BYTE; break;
            // case Texture::kABGR:        internalFormat = GL_RGBA;        sourceFormat = GL_RGBA;            sourceType = GL_UNSIGNED_BYTE; break;
#endif
#ifdef Rtt_NXS_ENV
            case Texture::kLuminanceAlpha:        internalFormat = GL_LUMINANCE_ALPHA;    sourceFormat = GL_LUMINANCE_ALPHA;        sourceType = GL_UNSIGNED_BYTE; break;
#endif
            default: Rtt_ASSERT_NOT_REACHED();
        }
    }

    void getFilterTokens( Texture::Filter filter, GLenum& minFilter, GLenum& magFilter )
    {
        switch( filter )
        {
            case Texture::kNearest:    minFilter = GL_NEAREST;    magFilter = GL_NEAREST;    break;
            case Texture::kLinear:    minFilter = GL_LINEAR;    magFilter = GL_LINEAR;    break;
            default: Rtt_ASSERT_NOT_REACHED();
        }
    }

    bool isPowerOfTwo( U32 x )
    {
        return x && !( x & ( x - 1 ) );
    }

#if defined( Rtt_OPENGLES )
    // Whole-token match in a space-separated GL_EXTENSIONS string
    bool hasExtension( const char *extensions, const char *name )
    {
        if ( ! extensions || ! name ) { return false; }

        const size_t len = strlen( name );
        for ( const char *p = strstr( extensions, name ); p; p = strstr( p + len, name ) )
        {
            const bool startsToken = ( p == extensions || ' ' == p[-1] );
            const bool endsToken = ( '\0' == p[len] || ' ' == p[len] );
            if ( startsToken && endsToken ) { return true; }
        }
        return false;
    }
#endif

    // Can this context build and sample mipmaps for a non-power-of-two texture?
    // Desktop GL 2.0+, OpenGL ES 3 and WebGL 2 always can. OpenGL ES 2 and WebGL 1
    // need GL_OES_texture_npot: without it such a texture is incomplete and draws black.
    bool supportsNonPowerOfTwoMipmaps()
    {
#if defined( Rtt_OPENGLES )
        static int sSupported = -1;
        if ( sSupported < 0 )
        {
            int major = 0;
            const char *version = (const char *)glGetString( GL_VERSION );
            if ( version )
            {
                // e.g. "OpenGL ES 3.2 ..." or "OpenGL ES 3.0 (WebGL 2.0)"
                const char *es = strstr( version, "OpenGL ES " );
                if ( es ) { sscanf( es + strlen( "OpenGL ES " ), "%d", & major ); }
            }
            const char *extensions = (const char *)glGetString( GL_EXTENSIONS );
            sSupported = ( major >= 3 || hasExtension( extensions, "GL_OES_texture_npot" ) ) ? 1 : 0;
        }
        return sSupported > 0;
#else
        return true;
#endif
    }

    bool canGenerateMipmaps()
    {
#if defined( __glew_h__ )
        // GLEW loads glGenerateMipmap at runtime (OpenGL 3.0 or ARB_framebuffer_object)
        return NULL != glGenerateMipmap;
#else
        return true;
#endif
    }

    GLenum convertWrapToken( Texture::Wrap wrap )
    {
        GLenum result = GL_CLAMP_TO_EDGE;

        switch( wrap )
        {
            case Texture::kClampToEdge:        result = GL_CLAMP_TO_EDGE; break;
            case Texture::kRepeat:            result = GL_REPEAT; break;
            case Texture::kMirroredRepeat:    result = GL_MIRRORED_REPEAT; break;
            default: Rtt_ASSERT_NOT_REACHED();
        }

        return result;
    }
}

// ----------------------------------------------------------------------------

namespace Rtt
{

// ----------------------------------------------------------------------------

GLTexture::GLTexture()
:   fCachedFormat( 0 ),
    fCachedWidth( 0 ),
    fCachedHeight( 0 ),
    fMipmapped( false )
{
}

// Sets GL_TEXTURE_MIN_FILTER for the bound texture, using mipmaps when the texture
// asks for them and this context can build them for a w x h texture.
void
GLTexture::ApplyMinFilter( const Texture& texture, U32 w, U32 h )
{
    GLenum minFilter;
    GLenum magFilter;
    getFilterTokens( texture.GetFilter(), minFilter, magFilter );

    fMipmapped = texture.IsMipmapped()
        && ! texture.IsTarget()
        && canGenerateMipmaps()
        && ( ( isPowerOfTwo( w ) && isPowerOfTwo( h ) ) || supportsNonPowerOfTwoMipmaps() );

    if ( fMipmapped )
    {
        minFilter = GL_LINEAR_MIPMAP_LINEAR;
    }

    glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter );
    GL_CHECK_ERROR();
}

// Rebuilds the mipmap chain of the bound texture from level 0.
// Must follow every upload, since glTexImage2D/glTexSubImage2D only write level 0.
void
GLTexture::GenerateMipmaps( const Texture& texture )
{
    if ( ! fMipmapped )
    {
        return;
    }

    // Clear errors left by earlier calls (release builds never read them),
    // so the check below only sees what glGenerateMipmap reports.
    for ( int i = 0; i < 8 && GL_NO_ERROR != glGetError(); i++ ) {}

    glGenerateMipmap( GL_TEXTURE_2D );

    if ( GL_NO_ERROR != glGetError() )
    {
        // The driver would not build mipmaps for this texture (e.g. its format).
        // Go back to plain filtering so it never samples as incomplete (black).
        GLenum minFilter;
        GLenum magFilter;
        getFilterTokens( texture.GetFilter(), minFilter, magFilter );
        glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter );
        fMipmapped = false;
        GL_LOG_ERROR( "glGenerateMipmap failed; using plain filtering for this texture" );
    }
}

GLint CalculateOptimalAlignment(U32 width, GLenum format)
{
    int bytesPerPixel = 4;
    
    switch(format) {
        case GL_ALPHA:
#if defined( Rtt_MetalANGLE)
        case GL_RED_EXT:
#else
        case GL_LUMINANCE:
#endif
            bytesPerPixel = 1;
            break;
            
        case GL_RGB:
            bytesPerPixel = 3;
            break;
            
        
        #if defined(GL_ABGR_EXT)
        case GL_ABGR_EXT:
        #endif
        case GL_RGBA:
            bytesPerPixel = 4;
            break;
            
#ifdef Rtt_NXS_ENV
        case GL_LUMINANCE_ALPHA:
            bytesPerPixel = 2;
            break;
#endif
        default: // Default
            bytesPerPixel = 4;
            break;
    }

    const U32 rowBytes = width * bytesPerPixel;
   
    if(rowBytes % 8 == 0) return 8;
    if(rowBytes % 4 == 0) return 4;
    if(rowBytes % 2 == 0) return 2;
    
    return 1; // No alignment
}

void
GLTexture::Create( CPUResource* resource )
{
    Rtt_ASSERT( CPUResource::kTexture == resource->GetType() || CPUResource::kVideoTexture == resource->GetType() );
    Texture* texture = static_cast<Texture*>( resource );

    SUMMED_TIMING( gltc, "Texture GPU Resource: Create" );

    GLuint name = 0;
    glGenTextures( 1, &name );
    fHandle = NameToHandle( name );
    GL_CHECK_ERROR();

    GLenum minFilter;
    GLenum magFilter;
    getFilterTokens( texture->GetFilter(), minFilter, magFilter );

    glBindTexture( GL_TEXTURE_2D, name );
    ApplyMinFilter( * texture, texture->GetWidth(), texture->GetHeight() );
    glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter );
    GL_CHECK_ERROR();

    GLenum wrapS = convertWrapToken( texture->GetWrapX() );
    GLenum wrapT = convertWrapToken( texture->GetWrapY() );
    glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS );
    glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT );
    GL_CHECK_ERROR();

    GLint internalFormat;
    GLenum format;
    GLenum type;
    Texture::Format textureFormat = texture->GetFormat();
    getFormatTokens( textureFormat, internalFormat, format, type );

    const U32 w = texture->GetWidth();
    const U32 h = texture->GetHeight();
    const U8* data = texture->GetData();
    {
//#if defined( Rtt_EMSCRIPTEN_ENV )
//        glPixelStorei( GL_UNPACK_ALIGNMENT, texture->GetByteAlignment() );
//        GL_CHECK_ERROR();
//#endif
        glPixelStorei(GL_UNPACK_ALIGNMENT, CalculateOptimalAlignment(w, internalFormat));
        GL_CHECK_ERROR();

        // It is valid to pass a NULL pointer, so allocation is done either way
        glTexImage2D( GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, data );
        GL_CHECK_ERROR();

        GenerateMipmaps( * texture );
        
        fCachedFormat = internalFormat;
        fCachedWidth = w;
        fCachedHeight = h;
    }
    texture->ReleaseData();

    DEBUG_PRINT( "%s : OpenGL name: %d\n",
                    Rtt_FUNCTION,
                    name );
}

void
GLTexture::Update( CPUResource* resource )
{
    Rtt_ASSERT( CPUResource::kTexture == resource->GetType() );
    Texture* texture = static_cast<Texture*>( resource );

    SUMMED_TIMING( gltu, "Texture GPU Resource: Update" );

    const U8* data = texture->GetData();
    if( data )
    {
        const U32 w = texture->GetWidth();
        const U32 h = texture->GetHeight();
        GLint internalFormat;
        GLenum format;
        GLenum type;
        getFormatTokens( texture->GetFormat(), internalFormat, format, type );

        glBindTexture( GL_TEXTURE_2D, GetName() );

        glPixelStorei(GL_UNPACK_ALIGNMENT, CalculateOptimalAlignment(w, internalFormat));
        GL_CHECK_ERROR();

        if (internalFormat == fCachedFormat && w == fCachedWidth && h == fCachedHeight )
        {
            glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, data );
        }
        else
        {
            // Size may have changed whether mipmaps are possible (power-of-two rule)
            ApplyMinFilter( * texture, w, h );
            glTexImage2D( GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, data );
            fCachedFormat = internalFormat;
            fCachedWidth = w;
            fCachedHeight = h;
        }
        GL_CHECK_ERROR();

        GenerateMipmaps( * texture );
    }
    texture->ReleaseData();
}

void
GLTexture::Destroy()
{
    GLuint name = GetName();
    if ( 0 != name )
    {
        glDeleteTextures( 1, &name );
        GL_CHECK_ERROR();
        fHandle = 0;
    }

    DEBUG_PRINT( "%s : OpenGL name: %d\n",
                    Rtt_FUNCTION,
                    name );
}

void
GLTexture::Bind( U32 unit )
{
    glActiveTexture( GL_TEXTURE0 + unit );
    glBindTexture( GL_TEXTURE_2D, GetName() );
    GL_CHECK_ERROR();
}

GLuint
GLTexture::GetName()
{
    return HandleToName( fHandle );
}

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------
